// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// What N1 and N2 share: their addresses, the frame N2 sends, and the check
// that a build runs on the board it was made for.

#pragma once

#include <Arduino.h>
#include <esp_mac.h>
#include <string.h>

constexpr uint8_t N1_MAC[6] = {0x68, 0xee, 0x8f, 0x4b, 0xa8, 0xcc};
constexpr uint8_t N2_MAC[6] = {0x68, 0xee, 0x8f, 0x50, 0x6c, 0xec};

constexpr uint8_t FRAME_VERSION = 1;

// N2 has no clock (it never joins Wi-Fi, so no SNTP): N1 stamps each frame
// when it arrives. seq counts every frame N2 sent since boot, so N1 can count
// the ones that never arrived.
struct __attribute__((packed)) Frame {
  uint8_t version;
  uint32_t seq;
  uint32_t uptime_s;
  uint32_t acked;    // earlier frames N1's radio acknowledged
  uint32_t rescans;  // channel searches since boot
  uint8_t channel;
};

// With two boards on the laptop, a build can land on the wrong one. Then it
// stops here and never starts the radio.
inline void require_board(const uint8_t (&expected)[6], const char *role) {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  if (memcmp(mac, expected, sizeof mac) == 0) return;
  for (;;) {
    Serial.printf("This build is for %s (%02x:%02x:%02x:%02x:%02x:%02x), "
                  "this board is %02x:%02x:%02x:%02x:%02x:%02x. Stopped.\n",
                  role, expected[0], expected[1], expected[2], expected[3], expected[4], expected[5],
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    delay(2000);
  }
}
