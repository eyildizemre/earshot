#include <Arduino.h>
#include <WiFi.h>
#include <string.h>

#include "link.h"
#include "ota.h"
#include "roles.h"
#include "uplink.h"
#include "version.h"

constexpr uint32_t REACHABILITY_RETRY_MS = 30000;

static const Secrets *keys = nullptr;
static Release latest = {};  // the server's last announcement

static void on_message(const Message &message) {
  if (strcmp(message.topic, "ota/latest") != 0) return;
  if (!ota_parse(message.payload, latest)) {
    latest = {};
    Serial.println("ota/latest: not a valid announcement, ignored");
    return;
  }
  Serial.printf("ota/latest: %s\n", latest.version);
}

// N2 and N3 hear of a version only once N1 runs it and has confirmed it, so a
// release that breaks N1 never reaches the others.
static Answer answer_for_leaf() {
  Answer answer = {};
  if (strcmp(latest.version, FW_VERSION) == 0 && !ota_unconfirmed()) {
    strlcpy(answer.ota_version, latest.version, sizeof answer.ota_version);
    memcpy(answer.ota_sha256, latest.sha256, sizeof answer.ota_sha256);
  }
  return answer;
}

static void on_packet(const Packet &packet) {
  if (packet.from == Role::n1) return;
  const Answer answer = answer_for_leaf();
  const bool answered = link_send(packet.from, &answer, sizeof answer);

  const Node &from = node_of(packet.from);
  Report report;
  if (packet.len >= sizeof report && packet.data[0] == REPORT_FORMAT) {
    memcpy(&report, packet.data, sizeof report);
    report.fw[sizeof report.fw - 1] = '\0';
    Serial.printf("%s: report %lu, fw %s, %d dBm, %s\n", from.name, static_cast<unsigned long>(report.seq),
                  report.fw, packet.rssi, answered ? "answered" : "answer not acknowledged");
  } else {
    Serial.printf("%s: packet in another format, %s\n", from.name, answered ? "answered" : "answer not acknowledged");
  }
}

static void confirm_when_working() {
  static bool checked = false;
  static uint32_t last_check = 0;
  if (!ota_unconfirmed() || !uplink_connected()) return;
  if (checked && millis() - last_check < REACHABILITY_RETRY_MS) return;
  checked = true;
  last_check = millis();
  if (ota_server_reachable()) {
    ota_confirm();
  } else {
    Serial.println("ota: update server not reachable yet");
  }
}

void n1_setup(const Secrets &secrets) {
  keys = &secrets;
  WiFi.mode(WIFI_STA);
  // Modem sleep turns the radio off between beacons, and ESP-NOW packets
  // that arrive meanwhile are lost. N1 is on USB, so it stays awake.
  WiFi.setSleep(false);
  // The default fast scan joins the first access point with the right name,
  // however weak. Scan every channel, so the strongest one wins.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setAutoReconnect(true);
  WiFi.begin(secrets.wifi_ssid);

  // ESP-NOW follows the channel of the access point N1 joins.
  if (!link_begin(secrets) || !link_add_peer(Role::n2, secrets) || !link_add_peer(Role::n3, secrets)) {
    Serial.println("esp-now: setup failed");
  }
}

void n1_loop() {
  // MQTT starts once Wi-Fi is up, and from then on reconnects on its own.
  static bool uplink_started = false;
  if (!uplink_started && WiFi.isConnected()) {
    uplink_begin(*keys);
    uplink_started = true;
  }

  Message message;
  while (uplink_receive(message)) on_message(message);
  Packet packet;
  while (link_receive(packet)) on_packet(packet);

  confirm_when_working();
  ota_check_deadline();
  if (uplink_connected() && ota_wanted(latest)) ota_install(latest);
}
