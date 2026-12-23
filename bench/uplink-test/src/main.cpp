// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// Uplink bench test: joins Wi-Fi and publishes a heartbeat to the earshot
// broker every 10 s, over MQTT over WebSocket with TLS: the path N1 uses.
// Each message is one line of InfluxDB line protocol, e.g.
//   uplink,node=n1 rssi=-61i,uptime=120i,heap=201234i,connects=1i 1795643478000000000
// so Grafana shows the link quality and whether the node stays connected.
// The timestamp comes from SNTP; until the clock is set, it is left out and
// the server stamps the line on arrival.
//
// Credentials live in src/secrets.h, which is never committed:
//   #define WIFI_SSID "..."
//   #define WIFI_PASSWORD ""   // empty for an open network
//   #define MQTT_USER "n1"
//   #define MQTT_PASSWORD "..."
//
// The U.FL antenna must be attached before this runs.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <mqtt_client.h>
#include <sys/time.h>
#include <time.h>

#if !__has_include("secrets.h")
#error "src/secrets.h is missing: see the comment at the top of src/main.cpp"
#endif
#include "secrets.h"

constexpr char BROKER_URI[] = "wss://earshot-mqtt.eyildizemre.com:443/";
constexpr char TOPIC[] = "earshot/n1/uplink";
constexpr uint32_t PERIOD_MS = 10000;
constexpr int KEEPALIVE_S = 60;          // Cloudflare drops WebSockets idle for ~100 s
constexpr time_t CLOCK_SET_AFTER = 1700000000;  // 2023: earlier means SNTP has not answered

esp_mqtt_client_handle_t mqtt;
volatile bool connected = false;
volatile uint32_t connects = 0;

static void on_mqtt(void *, esp_event_base_t, int32_t id, void *data) {
  const auto *event = static_cast<esp_mqtt_event_handle_t>(data);
  switch (static_cast<esp_mqtt_event_id_t>(id)) {
    case MQTT_EVENT_CONNECTED:
      connected = true;
      connects = connects + 1;
      Serial.println("MQTT connected");
      break;
    case MQTT_EVENT_DISCONNECTED:
      connected = false;
      Serial.println("MQTT disconnected");
      break;
    case MQTT_EVENT_ERROR:
      // connect code 5 means a wrong user or password
      Serial.printf("MQTT error: type %d, connect code %d, TLS error 0x%x\n",
                    event->error_handle->error_type,
                    event->error_handle->connect_return_code,
                    event->error_handle->esp_tls_last_esp_err);
      break;
    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);  // give the USB serial port time to appear on the host

  WiFi.mode(WIFI_STA);
  // The default fast scan joins the first access point with the right name,
  // scanning from channel 1 up, however weak it is. Scan every channel, so
  // the strongest one wins.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print('.');
  }
  Serial.printf(" connected: %s, RSSI %d dBm, channel %d\n",
                WiFi.localIP().toString().c_str(), WiFi.RSSI(), static_cast<int>(WiFi.channel()));

  configTime(0, 0, "pool.ntp.org");

  esp_mqtt_client_config_t cfg = {};
  cfg.broker.address.uri = BROKER_URI;
  cfg.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
  cfg.credentials.username = MQTT_USER;
  cfg.credentials.authentication.password = MQTT_PASSWORD;
  cfg.session.keepalive = KEEPALIVE_S;
  mqtt = esp_mqtt_client_init(&cfg);
  esp_mqtt_client_register_event(mqtt, MQTT_EVENT_ANY, on_mqtt, nullptr);
  esp_mqtt_client_start(mqtt);  // reconnects on its own after a drop
}

void loop() {
  delay(PERIOD_MS);
  if (!connected) {
    Serial.println("not connected, heartbeat skipped");
    return;
  }

  char line[160];
  int n = snprintf(line, sizeof line, "uplink,node=n1 rssi=%di,uptime=%lui,heap=%lui,connects=%lui",
                   WiFi.RSSI(), static_cast<unsigned long>(millis() / 1000),
                   static_cast<unsigned long>(ESP.getFreeHeap()),
                   static_cast<unsigned long>(connects));
  timeval now;
  gettimeofday(&now, nullptr);
  if (now.tv_sec > CLOCK_SET_AFTER) {
    snprintf(line + n, sizeof line - n, " %lld",
             static_cast<long long>(now.tv_sec) * 1000000000LL + static_cast<long long>(now.tv_usec) * 1000LL);
  }

  const int id = esp_mqtt_client_publish(mqtt, TOPIC, line, 0, 1, 0);
  Serial.printf("%s -> %s\n", line, id < 0 ? "publish failed" : "sent");
}
