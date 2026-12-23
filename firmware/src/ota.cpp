// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "ota.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_timer.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <string.h>

#include "hex.h"
#include "version.h"

constexpr char SERVER[] = "https://earshot-ota.eyildizemre.com";
constexpr uint32_t CONFIRM_TIMEOUT_MS = 5 * 60 * 1000;
constexpr uint32_t RETRY_MS = 10 * 60 * 1000;
constexpr int HTTP_TIMEOUT_MS = 15000;

// NVS: "trying" holds the version being installed until it confirms;
// "failed" the last version that never did.
constexpr char NAMESPACE[] = "ota";

static bool unconfirmed = false;
static esp_timer_handle_t deadline = nullptr;
static char failed[16] = "";
static bool waiting = false;  // after a failed install, until RETRY_MS passed
static uint32_t failed_at = 0;

static void image_url(char (&url)[96], const char *version) {
  snprintf(url, sizeof url, "%s/earshot-%s.bin", SERVER, version);
}

// Runs in the esp_timer task, which keeps running when the loop hangs.
static void on_deadline(void *) {
  Serial.printf("ota: %s not confirmed in time, rolling back\n", FW_VERSION);
  delay(100);
  esp_ota_mark_app_invalid_rollback_and_reboot();
}

void ota_begin() {
  esp_ota_img_states_t state;
  unconfirmed = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                state == ESP_OTA_IMG_PENDING_VERIFY;

  Preferences nvs;
  nvs.begin(NAMESPACE, false);
  if (!unconfirmed && nvs.isKey("trying")) {
    const String trying = nvs.getString("trying");
    if (trying != FW_VERSION) {
      Serial.printf("ota: %s did not confirm, back on %s\n", trying.c_str(), FW_VERSION);
      nvs.putString("failed", trying.c_str());
    }
    nvs.remove("trying");
  }
  if (nvs.isKey("failed")) nvs.getString("failed", failed, sizeof failed);
  nvs.end();

  if (unconfirmed) {
    esp_timer_create_args_t args = {};
    args.callback = on_deadline;
    args.name = "ota_deadline";
    esp_timer_create(&args, &deadline);
    esp_timer_start_once(deadline, static_cast<uint64_t>(CONFIRM_TIMEOUT_MS) * 1000);
    Serial.printf("ota: %s is unconfirmed: it rolls back unless it confirms within %lu s\n", FW_VERSION,
                  static_cast<unsigned long>(CONFIRM_TIMEOUT_MS / 1000));
  }
}

bool ota_unconfirmed() { return unconfirmed; }

const char *ota_failed() { return failed; }

void ota_confirm() {
  if (!unconfirmed) return;
  esp_timer_stop(deadline);
  esp_ota_mark_app_valid_cancel_rollback();
  unconfirmed = false;
  Preferences nvs;
  nvs.begin(NAMESPACE, false);
  nvs.remove("trying");
  nvs.end();
  Serial.printf("ota: %s confirmed\n", FW_VERSION);
}

static bool safe_version(const char *version) {
  const size_t len = strlen(version);
  if (len == 0 || len >= sizeof Release::version) return false;
  for (const char *c = version; *c != '\0'; c++) {
    if (!isalnum(static_cast<unsigned char>(*c)) && *c != '.' && *c != '-') return false;
  }
  return true;
}

bool ota_parse(const char *json, Release &out) {
  JsonDocument doc;
  if (deserializeJson(doc, json) != DeserializationError::Ok) return false;
  const char *version = doc["version"];
  const char *sha256 = doc["sha256"];
  if (version == nullptr || sha256 == nullptr || !safe_version(version)) return false;
  if (!parse_hex(sha256, out.sha256, sizeof out.sha256)) return false;
  strlcpy(out.version, version, sizeof out.version);
  return true;
}

bool ota_wanted(const Release &release) {
  if (release.version[0] == '\0' || unconfirmed) return false;
  if (strcmp(release.version, FW_VERSION) == 0 || strcmp(release.version, failed) == 0) return false;
  return !waiting || millis() - failed_at >= RETRY_MS;
}

// Streams the image into the free slot, hashing it on the way. Returns an
// error message, or nullptr when the slot holds a complete, valid image
// with the expected hash.
static const char *download(const Release &release, const esp_partition_t *slot) {
  char url[96];
  image_url(url, release.version);
  esp_http_client_config_t config = {};
  config.url = url;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.timeout_ms = HTTP_TIMEOUT_MS;
  esp_http_client_handle_t http = esp_http_client_init(&config);
  if (esp_http_client_open(http, 0) != ESP_OK) {
    esp_http_client_cleanup(http);
    return "cannot reach the update server";
  }
  const int64_t length = esp_http_client_fetch_headers(http);
  const int status = esp_http_client_get_status_code(http);
  if (status != 200 || length > static_cast<int64_t>(slot->size)) {
    esp_http_client_cleanup(http);
    return status != 200 ? "the server does not serve this version" : "image larger than the slot";
  }

  esp_ota_handle_t ota;
  if (esp_ota_begin(slot, length > 0 ? length : OTA_SIZE_UNKNOWN, &ota) != ESP_OK) {
    esp_http_client_cleanup(http);
    return "cannot prepare the update slot";
  }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  static uint8_t buffer[4096];
  const char *error = nullptr;
  int n;
  while ((n = esp_http_client_read(http, reinterpret_cast<char *>(buffer), sizeof buffer)) > 0) {
    mbedtls_sha256_update(&sha, buffer, n);
    if (esp_ota_write(ota, buffer, n) != ESP_OK) {
      error = "flash write failed";
      break;
    }
  }
  if (error == nullptr && (n < 0 || !esp_http_client_is_complete_data_received(http))) {
    error = "download cut short";
  }
  esp_http_client_cleanup(http);
  uint8_t digest[32];
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);

  if (error == nullptr && memcmp(digest, release.sha256, sizeof digest) != 0) error = "SHA-256 mismatch";
  if (error != nullptr) {
    esp_ota_abort(ota);
    return error;
  }
  return esp_ota_end(ota) == ESP_OK ? nullptr : "not a valid image";  // esp_ota_end checks the image
}

void ota_install(const Release &release) {
  const esp_partition_t *slot = esp_ota_get_next_update_partition(nullptr);
  Serial.printf("ota: installing %s into %s\n", release.version, slot->label);
  const char *error = download(release, slot);
  if (error == nullptr && esp_ota_set_boot_partition(slot) != ESP_OK) error = "cannot select the new slot";
  if (error != nullptr) {
    Serial.printf("ota: %s failed: %s; next try in %lu min\n", release.version, error,
                  static_cast<unsigned long>(RETRY_MS / 60000));
    waiting = true;
    failed_at = millis();
    return;
  }
  Preferences nvs;
  nvs.begin(NAMESPACE, false);
  nvs.putString("trying", release.version);
  nvs.end();
  Serial.printf("ota: %s installed, restarting\n", release.version);
  delay(100);
  esp_restart();
}

bool ota_server_reachable() {
  char url[96];
  image_url(url, FW_VERSION);
  esp_http_client_config_t config = {};
  config.url = url;
  config.method = HTTP_METHOD_HEAD;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.timeout_ms = HTTP_TIMEOUT_MS;
  esp_http_client_handle_t http = esp_http_client_init(&config);
  const bool ok = esp_http_client_perform(http) == ESP_OK && esp_http_client_get_status_code(http) == 200;
  esp_http_client_cleanup(http);
  return ok;
}
