#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <string.h>

#include "link.h"
#include "ota.h"
#include "roles.h"
#include "version.h"

constexpr uint32_t REPORT_MS = 1000;
constexpr int FAILS_BEFORE_SEARCH = 3;
constexpr uint32_t WIFI_JOIN_TIMEOUT_MS = 30000;

static const Secrets *keys = nullptr;
static Report report = {};

static bool send_report() {
  const bool ok = link_send(Role::n1, &report, sizeof report);
  report.seq = report.seq + 1;
  return ok;
}

static bool try_channel(uint8_t channel) {
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  return send_report();
}

// ESP-NOW works only when both radios sit on the same channel, and N1's is
// that of whichever access point it joined. Try the channels the network is
// heard on first, then all of them: a power cut takes the router down, not N1.
static void search_channel() {
  const int found = WiFi.scanNetworks(false, false, false, 120, 0, keys->wifi_ssid);
  for (int i = 0; i < found; i++) {
    const uint8_t channel = WiFi.channel(i);
    if (try_channel(channel)) {
      Serial.printf("esp-now: N1 answered on channel %u\n", channel);
      WiFi.scanDelete();
      return;
    }
  }
  WiFi.scanDelete();
  for (uint8_t channel = 1; channel <= 13; channel++) {
    if (try_channel(channel)) {
      Serial.printf("esp-now: N1 answered on channel %u\n", channel);
      return;
    }
  }
  Serial.println("esp-now: N1 did not answer on any channel");
}

// Leaves the ESP-NOW channel for the access point's, and returns only if the
// update failed.
static void install_over_wifi(const Release &release) {
  Serial.printf("ota: %s announced, joining Wi-Fi\n", release.version);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.begin(keys->wifi_ssid);
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_JOIN_TIMEOUT_MS) delay(100);
  if (WiFi.status() == WL_CONNECTED) {
    ota_install(release);
  } else {
    Serial.println("ota: could not join Wi-Fi");
  }
  WiFi.disconnect();
  search_channel();
}

static void on_answer(const Answer &answer) {
  ota_confirm();  // N1 answered: this version works
  Release release = {};
  memcpy(release.version, answer.ota_version, sizeof release.version);
  release.version[sizeof release.version - 1] = '\0';
  memcpy(release.sha256, answer.ota_sha256, sizeof release.sha256);
  if (ota_wanted(release)) install_over_wifi(release);
}

void leaf_setup(const Secrets &secrets) {
  keys = &secrets;
  report.format = REPORT_FORMAT;
  strlcpy(report.fw, FW_VERSION, sizeof report.fw);

  WiFi.mode(WIFI_STA);  // the radio on, no network joined
  if (!link_begin(secrets) || !link_add_peer(Role::n1, secrets)) Serial.println("esp-now: setup failed");
  search_channel();
}

void leaf_loop() {
  static uint32_t last_report = 0;
  static int fails_in_row = 0;
  if (millis() - last_report >= REPORT_MS) {
    last_report = millis();
    if (send_report()) {
      fails_in_row = 0;
    } else if (++fails_in_row >= FAILS_BEFORE_SEARCH) {
      fails_in_row = 0;
      search_channel();
    }
  }

  Packet packet;
  while (link_receive(packet)) {
    if (packet.from != Role::n1 || packet.len < sizeof(Answer)) continue;
    Answer answer;
    memcpy(&answer, packet.data, sizeof answer);
    on_answer(answer);
  }
  ota_check_deadline();
}
