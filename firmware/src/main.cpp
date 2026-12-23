// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// earshot node firmware, one image for N1, N2 and N3. The board finds its
// role by its MAC address and runs it once its secrets are provisioned; until
// then it only answers provisioning commands over USB serial.

#include <Arduino.h>
#include <esp_mac.h>

#include "node.h"
#include "ota.h"
#include "power.h"
#include "provisioning.h"
#include "roles.h"
#include "version.h"

constexpr uint32_t REPORT_MS = 5000;

const Node *self = nullptr;
Secrets secrets;
const char *missing = nullptr;  // the first secret not provisioned yet

// Keeps a new version unconfirmed until it has shown that it works (ota.h),
// instead of the Arduino core confirming it at boot. The core declares it
// in C, so the override needs C linkage.
extern "C" bool verifyRollbackLater() { return true; }

void setup() {
  Serial.setTxBufferSize(2048);  // N1's status and event lines in one piece
  Serial.begin(115200);
  // With no program reading the port, each print would wait out a timeout
  // and stretch the loop: drop the output instead.
  Serial.setTxTimeoutMs(0);
  self = find_self();
  if (self == nullptr) return;
  power_check_at_boot();
  missing = load_secrets(*self, secrets);
  if (missing != nullptr) return;

  ota_begin();
  switch (self->role) {
    case Role::n1: n1_setup(secrets); break;
    case Role::n2: n2_setup(*self, secrets); break;
    case Role::n3: n3_setup(*self, secrets); break;
  }
}

void loop() {
  static uint32_t last_report = 0;
  const bool report = millis() - last_report >= REPORT_MS;
  if (report) last_report = millis();

  if (self == nullptr) {
    if (report) {
      uint8_t m[6];
      esp_read_mac(m, ESP_MAC_WIFI_STA);
      Serial.printf("earshot %s: board %02x:%02x:%02x:%02x:%02x:%02x is not in the node table\n", FW_VERSION,
                    m[0], m[1], m[2], m[3], m[4], m[5]);
    }
    delay(10);
    return;
  }

  serve_provisioning(*self);
  if (missing != nullptr) {
    if (report) Serial.printf("earshot %s, %s: not provisioned, missing %s\n", FW_VERSION, self->name, missing);
  } else {
    switch (self->role) {
      case Role::n1: n1_loop(); break;
      case Role::n2: n2_loop(); break;
      case Role::n3: n3_loop(); break;
    }
  }
  delay(10);
}
