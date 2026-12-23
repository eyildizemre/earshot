// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// ESP-NOW bench test, N2's side: every 5 s, send one frame to N1 and see
// whether N1's radio acknowledged it.
//
// N2 never joins Wi-Fi, but ESP-NOW only works when both radios sit on the
// same channel, and N1's channel is whatever the access point it joined uses.
// So N2 scans for the network's name and tries each channel it is heard on
// until N1 answers: the dorm has several access points on different channels,
// and the one N2 hears best need not be N1's. If the
// network is not on the air (a power cut takes the router down, not N1), N2
// tries every channel. After three unacknowledged frames in a row it searches
// again.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include "link.h"

#if !__has_include("secrets.h")
#error "src/secrets.h is missing: copy it from bench/uplink-test/src/"
#endif
#include "secrets.h"
// N2 needs only the network's name. Dropping the rest makes any use of a
// server credential in this build a compile error.
#undef WIFI_PASSWORD
#undef MQTT_USER
#undef MQTT_PASSWORD

constexpr uint32_t PERIOD_MS = 5000;
constexpr int FAILS_BEFORE_SEARCH = 3;
constexpr uint32_t ACK_TIMEOUT_MS = 100;

volatile int last_status = -1;  // -1 while a frame is in flight

Frame frame = {FRAME_VERSION, 0, 0, 0, 0, 0};
int fails_in_row = 0;

static void on_sent(const esp_now_send_info_t *, esp_now_send_status_t status) {
  last_status = status == ESP_NOW_SEND_SUCCESS ? 1 : 0;
}

// Sends one frame and waits for the radio's verdict. Every frame, search
// probes included, gets its own seq, so N1 never sees one twice.
static bool send_frame() {
  frame.uptime_s = millis() / 1000;
  last_status = -1;
  bool ok = false;
  if (esp_now_send(N1_MAC, reinterpret_cast<const uint8_t *>(&frame), sizeof frame) == ESP_OK) {
    const uint32_t start = millis();
    while (last_status < 0 && millis() - start < ACK_TIMEOUT_MS) delay(1);
    ok = last_status == 1;
  }
  frame.seq = frame.seq + 1;
  if (ok) frame.acked = frame.acked + 1;
  return ok;
}

static bool try_channel(uint8_t channel) {
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  frame.channel = channel;
  return send_frame();
}

static void search_channel() {
  frame.rescans = frame.rescans + 1;

  const int found = WiFi.scanNetworks(false, false, false, 120, 0, WIFI_SSID);
  for (int i = 0; i < found; i++) {
    const uint8_t channel = WiFi.channel(i);
    Serial.printf("network heard on channel %u at %d dBm: ", channel, static_cast<int>(WiFi.RSSI(i)));
    if (try_channel(channel)) {
      Serial.println("N1 answered");
      WiFi.scanDelete();
      return;
    }
    Serial.println("no answer");
  }
  WiFi.scanDelete();

  Serial.println(found > 0 ? "N1 not on the network's channels, trying all"
                           : "network not heard, trying all channels");
  for (uint8_t channel = 1; channel <= 13; channel++) {
    if (try_channel(channel)) {
      Serial.printf("N1 answered on channel %u\n", channel);
      return;
    }
  }
  Serial.println("N1 did not answer on any channel");
}

void setup() {
  Serial.begin(115200);
  // With no program reading the port, each print would wait out a timeout
  // and stretch the loop: drop the output instead.
  Serial.setTxTimeoutMs(0);
  delay(2000);  // give the USB serial port time to appear on the host
  require_board(N2_MAC, "N2");

  WiFi.mode(WIFI_STA);  // the radio on, no network joined
  if (esp_now_init() != ESP_OK) {
    Serial.println("esp_now_init failed");
    for (;;) delay(1000);
  }
  esp_now_register_send_cb(on_sent);

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, N1_MAC, sizeof N1_MAC);
  peer.channel = 0;  // whatever channel the radio is on
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;  // the bench test sends in the clear
  esp_now_add_peer(&peer);

  search_channel();
}

void loop() {
  delay(PERIOD_MS);

  const uint32_t seq = frame.seq;
  const bool ok = send_frame();
  Serial.printf("seq %lu on channel %u: %s\n", static_cast<unsigned long>(seq), frame.channel,
                ok ? "acknowledged" : "no ack");
  if (ok) {
    fails_in_row = 0;
  } else if (++fails_in_row >= FAILS_BEFORE_SEARCH) {
    fails_in_row = 0;
    search_channel();
  }
}
