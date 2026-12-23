// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "leaf.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <stddef.h>
#include <string.h>

#include "board.h"
#include "ota.h"
#include "power.h"
#include "version.h"

constexpr int FAILS_BEFORE_SEARCH = 3;
constexpr uint32_t WIFI_JOIN_TIMEOUT_MS = 30000;
constexpr uint32_t LED_STALE_MS = 10000;  // without N1's answers the verdict is stale: LED off
constexpr uint8_t LED_PIN = D3;

static const Secrets *keys = nullptr;
static bool is_n2 = false;  // has the LED, and sleeps when N1 says so
static uint32_t last_answer_ms = 0;
static int fails_in_row = 0;
static uint8_t channel = 1;

static bool send_once(Report &report) {
  report.format = REPORT_FORMAT;
  report.bands = BAND_COUNT;
  report.uptime_s = millis() / 1000;
  report.battery_mv = battery_mv();
  report.usb = on_usb();
  report.reset = static_cast<uint8_t>(esp_reset_reason());
  strlcpy(report.fw, FW_VERSION, sizeof report.fw);
  strlcpy(report.ota_failed, ota_failed(), sizeof report.ota_failed);
  return link_send(Role::n1, &report, sizeof report);
}

uint8_t leaf_channel() { return channel; }

void leaf_set_channel(uint8_t c) {
  channel = c;
  esp_wifi_set_channel(c, WIFI_SECOND_CHAN_NONE);
}

static bool probe(uint8_t c) {
  leaf_set_channel(c);
  Report empty = {};
  empty.door = DOOR_NONE;
  return send_once(empty);
}

bool leaf_search_channel() {
  const int found = WiFi.scanNetworks(false, false, false, 120, 0, keys->wifi_ssid);
  bool answered = false;
  for (int i = 0; i < found && !answered; i++) answered = probe(WiFi.channel(i));
  WiFi.scanDelete();
  for (uint8_t c = 1; c <= 13 && !answered; c++) answered = probe(c);
  if (answered) {
    Serial.printf("esp-now: N1 answered on channel %u\n", channel);
  } else {
    Serial.println("esp-now: N1 did not answer on any channel");
  }
  return answered;
}

bool leaf_send(Report &report) {
  if (send_once(report)) {
    fails_in_row = 0;
    return true;
  }
  if (++fails_in_row >= FAILS_BEFORE_SEARCH) {
    fails_in_row = 0;
    leaf_search_channel();
  }
  return false;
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
  leaf_search_channel();
}

static void on_answer(const Answer &answer) {
  ota_confirm();  // N1 answered: this version works
  last_answer_ms = millis();
  if (is_n2) digitalWrite(LED_PIN, answer.led ? HIGH : LOW);
  if (is_n2 && answer.sleep_s > 0) {
    digitalWrite(LED_PIN, LOW);
    power_sleep(Sleep::wait_for_n1, answer.sleep_s);
  }
  Release release = {};
  memcpy(release.version, answer.ota_version, sizeof release.version);
  release.version[sizeof release.version - 1] = '\0';
  memcpy(release.sha256, answer.ota_sha256, sizeof release.sha256);
  if (ota_wanted(release)) install_over_wifi(release);
}

void leaf_begin(const Node &self, const Secrets &secrets) {
  keys = &secrets;
  is_n2 = self.role == Role::n2;
  if (is_n2) {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);
  }
  WiFi.mode(WIFI_STA);  // the radio on, no network joined
  if (!link_begin(secrets) || !link_add_peer(Role::n1, secrets)) Serial.println("esp-now: setup failed");
}

bool leaf_take_answers() {
  bool any = false;
  Packet packet;
  while (link_receive(packet)) {
    // An older N1 sends a shorter answer: the fields it lacks stay zero.
    if (packet.from != Role::n1 || packet.len < offsetof(Answer, sleep_s)) continue;
    Answer answer = {};
    memcpy(&answer, packet.data, packet.len < sizeof answer ? packet.len : sizeof answer);
    any = true;
    on_answer(answer);
  }
  if (is_n2 && millis() - last_answer_ms >= LED_STALE_MS) digitalWrite(LED_PIN, LOW);
  return any;
}

uint32_t leaf_last_answer_ms() { return last_answer_ms; }
