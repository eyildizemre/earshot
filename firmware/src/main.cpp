// earshot node firmware, one image for N1, N2 and N3
// (docs/scratch/firmware-design.md).
// So far: the board finds its role, loads its secrets and answers
// provisioning commands over USB serial.

#include <Arduino.h>
#include <esp_mac.h>

#include "node.h"
#include "provisioning.h"
#include "version.h"

constexpr uint32_t REPORT_MS = 5000;

const Node *self = nullptr;
Secrets secrets;
const char *missing = nullptr;  // the first secret not provisioned yet

void setup() {
  Serial.begin(115200);
  // With no program reading the port, each print would wait out a timeout
  // and stretch the loop: drop the output instead.
  Serial.setTxTimeoutMs(0);
  self = find_self();
  if (self != nullptr) missing = load_secrets(*self, secrets);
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
  if (report) {
    Serial.printf("earshot %s, %s in %s: %s%s\n", FW_VERSION, self->name, self->area,
                  missing != nullptr ? "not provisioned, missing " : "provisioned",
                  missing != nullptr ? missing : "");
  }
  delay(10);
}
