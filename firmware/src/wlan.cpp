// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "wlan.h"

#include <Arduino.h>
#include <WiFi.h>
#include <string.h>

constexpr uint32_t RSSI_CHECK_MS = 60000;
constexpr int RSSI_WINDOW = 5;  // readings averaged before a scan
// In the dorm a weak access point averages -71 dBm or worse over five
// readings, the good one -70 or better.
constexpr int WEAK_MEAN_RSSI = -68;
constexpr int BETTER_BY_DB = 8;
constexpr uint32_t SCAN_MS_PER_CHANNEL = 120;  // about 1.5 s for all channels
constexpr uint32_t STUCK_MS = 60000;

static const char *network = nullptr;

// Written by the Arduino core's event task, except where noted.
static uint8_t last_bssid[6];
static uint8_t last_channel = 0;
static volatile bool joined = false;
static volatile bool leaving = false;  // set by loop() before it leaves a weak access point
static volatile uint32_t joins = 0;
static volatile uint8_t lost_reason = 0;

// Every channel is scanned, so the strongest access point wins: the default
// scan joins the first with the right name, however weak.
static void join_strongest() {
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.begin(network);
}

// The scan starts on the access point's channel and ends when it is found, so
// N1 stays on the channel N2 sends on.
static void join_last() {
  WiFi.setScanMethod(WIFI_FAST_SCAN);
  WiFi.begin(network, nullptr, last_channel, last_bssid);
}

static void on_joined(arduino_event_t *event) {
  const auto &info = event->event_info.wifi_sta_connected;
  memcpy(last_bssid, info.bssid, sizeof last_bssid);
  last_channel = info.channel;
  joined = true;
  joins = joins + 1;
}

// Comes after a drop and after every failed attempt, so each attempt that
// fails starts the next. The core's own reconnect is off: it gives up on
// reasons it does not know, and always scans every channel.
static void on_lost(arduino_event_t *event) {
  const uint8_t reason = event->event_info.wifi_sta_disconnected.reason;
  Serial.printf("wifi: %s, reason %u\n", joined ? "lost" : "not joined", reason);
  const bool return_to_last = joined && !leaving;
  if (joined) lost_reason = reason;
  joined = false;
  leaving = false;
  if (return_to_last) {
    join_last();
  } else {
    join_strongest();
  }
}

void wlan_begin(const char *ssid) {
  network = ssid;
  WiFi.mode(WIFI_STA);
  // Modem sleep turns the radio off between beacons, and ESP-NOW packets
  // that arrive meanwhile are lost. N1 is on USB, so it stays awake.
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(false);
  WiFi.onEvent(on_joined, ARDUINO_EVENT_WIFI_STA_CONNECTED);
  WiFi.onEvent(on_lost, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  join_strongest();
}

// N1 stays on the access point it joined, however weak it becomes, and a weak
// one cannot carry the uplink. The signal is read once a minute, and when the
// last five readings average weak, N1 scans for the network. Only an access
// point at least 8 dB stronger is worth the move. A scan takes N1 off its
// channel, and N2's reports sent meanwhile are lost: the average keeps a
// single dip from starting one, and after a scan five new readings are needed.
static void leave_weak() {
  static uint32_t last_check = 0;
  static int readings[RSSI_WINDOW];
  static int count = 0;  // readings since the last scan or disconnect
  const int16_t found = WiFi.scanComplete();
  if (found >= 0) {
    int best = -127;
    for (int i = 0; i < found; i++) best = max(best, static_cast<int>(WiFi.RSSI(static_cast<uint8_t>(i))));
    WiFi.scanDelete();
    if (WiFi.isConnected() && best >= WiFi.RSSI() + BETTER_BY_DB) {
      leaving = true;
      WiFi.disconnect();
    }
    return;
  }
  if (found == WIFI_SCAN_RUNNING || millis() - last_check < RSSI_CHECK_MS) return;
  last_check = millis();
  if (!WiFi.isConnected()) {
    count = 0;
    return;
  }
  readings[count % RSSI_WINDOW] = WiFi.RSSI();
  if (++count < RSSI_WINDOW) return;
  int sum = 0;
  for (int reading : readings) sum += reading;
  if (sum >= WEAK_MEAN_RSSI * RSSI_WINDOW) return;
  count = 0;
  WiFi.scanNetworks(true, false, false, SCAN_MS_PER_CHANNEL, 0, network);
}

// An attempt that could not even start brings no event, and an access point
// may let N1 in without giving it an address: either way it starts over.
static void unstick() {
  static uint32_t down_since = 0;
  if (WiFi.isConnected()) {
    down_since = millis();
  } else if (millis() - down_since >= STUCK_MS) {
    down_since = millis();
    if (joined) {
      leaving = true;
      WiFi.disconnect();
    } else {
      join_strongest();
    }
  }
}

void wlan_loop() {
  leave_weak();
  unstick();
}

uint8_t wlan_lost_reason() { return lost_reason; }

// The access point to return to is made up, so the attempt fails and the
// fallback is tried as well.
bool wlan_rehearse() {
  static bool dropped = false;
  static uint32_t joins_before = 0;
  if (!dropped) {
    dropped = true;
    joins_before = joins;
    last_bssid[5] ^= 0xff;
    WiFi.disconnect();
  }
  return joins != joins_before && WiFi.isConnected();
}
