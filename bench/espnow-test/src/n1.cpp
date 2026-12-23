// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// ESP-NOW bench test, N1's side: joins Wi-Fi like bench/uplink-test, receives
// N2's frames over ESP-NOW and forwards each to the broker as one line of
// InfluxDB line protocol, e.g.
//   espnow,node=n2 seq=41i,rssi=-48i,channel=6i,acked=40i,rescans=1i,uptime=205i,lost=0i,repeats=0i,restarts=0i 1795643478000000000
// stamped with N1's clock when the frame arrived. N1 keeps its own uplink
// heartbeat too, with the access point it is on and the number of frames
// received.
//
// lost counts seq numbers that never arrived. A frame whose seq is not newer
// than the last one is a repeat and is dropped, unless N2's uptime went down,
// which means N2 restarted and counts from 0 again.
//
// Credentials live in src/secrets.h, the same file as bench/uplink-test's.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_now.h>
#include <freertos/queue.h>
#include <mqtt_client.h>
#include <sys/time.h>
#include <time.h>

#include "link.h"

#if !__has_include("secrets.h")
#error "src/secrets.h is missing: copy it from bench/uplink-test/src/"
#endif
#include "secrets.h"

constexpr char BROKER_URI[] = "wss://earshot-mqtt.eyildizemre.com:443/";
constexpr char UPLINK_TOPIC[] = "earshot/n1/uplink";
constexpr char ESPNOW_TOPIC[] = "earshot/n2/espnow";
constexpr uint32_t HEARTBEAT_MS = 10000;
constexpr int KEEPALIVE_S = 60;                 // Cloudflare drops WebSockets idle for ~100 s
constexpr time_t CLOCK_SET_AFTER = 1700000000;  // 2023: earlier means SNTP has not answered

struct Arrival {
  Frame frame;
  int rssi;
  int64_t time_ns;  // 0 while the clock is not set
};

esp_mqtt_client_handle_t mqtt;
QueueHandle_t arrivals;
volatile bool connected = false;
volatile uint32_t connects = 0;
volatile uint32_t received = 0;
volatile uint32_t overflows = 0;
uint32_t wifi_ms = 0;  // how long joining Wi-Fi took at boot

static int64_t now_ns() {
  timeval now;
  gettimeofday(&now, nullptr);
  if (now.tv_sec <= CLOCK_SET_AFTER) return 0;
  return static_cast<int64_t>(now.tv_sec) * 1000000000LL + static_cast<int64_t>(now.tv_usec) * 1000LL;
}

// Runs in the Wi-Fi task: copy the frame out and return.
static void on_received(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (memcmp(info->src_addr, N2_MAC, sizeof N2_MAC) != 0) return;
  if (len != sizeof(Frame) || data[0] != FRAME_VERSION) return;
  Arrival a;
  memcpy(&a.frame, data, sizeof a.frame);
  a.rssi = info->rx_ctrl->rssi;
  a.time_ns = now_ns();
  received = received + 1;
  if (xQueueSend(arrivals, &a, 0) != pdTRUE) overflows = overflows + 1;
}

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

static void publish(const char *topic, char *line, size_t size, int n, int64_t time_ns) {
  if (time_ns != 0) snprintf(line + n, size - n, " %lld", static_cast<long long>(time_ns));
  if (!connected) {
    Serial.printf("%s -> not connected, dropped\n", line);
    return;
  }
  const int id = esp_mqtt_client_publish(mqtt, topic, line, 0, 1, 0);
  Serial.printf("%s -> %s\n", line, id < 0 ? "publish failed" : "sent");
}

// Counters about N2's frames, kept by N1.
bool seen_any = false;
uint32_t last_seq = 0;
uint32_t last_uptime = 0;
uint32_t lost = 0;
uint32_t repeats = 0;
uint32_t restarts = 0;

static void forward(const Arrival &a) {
  const Frame &f = a.frame;
  if (seen_any && f.seq <= last_seq) {
    if (f.uptime_s >= last_uptime) {
      repeats = repeats + 1;
      Serial.printf("seq %lu again, dropped\n", static_cast<unsigned long>(f.seq));
      return;
    }
    restarts = restarts + 1;  // a new boot: seq starts over
  } else if (seen_any) {
    lost += f.seq - last_seq - 1;
  }
  seen_any = true;
  last_seq = f.seq;
  last_uptime = f.uptime_s;

  char line[256];
  const int n = snprintf(line, sizeof line,
                         "espnow,node=n2 seq=%lui,rssi=%di,channel=%ui,acked=%lui,rescans=%lui,uptime=%lui,"
                         "lost=%lui,repeats=%lui,restarts=%lui",
                         static_cast<unsigned long>(f.seq), a.rssi, f.channel,
                         static_cast<unsigned long>(f.acked), static_cast<unsigned long>(f.rescans),
                         static_cast<unsigned long>(f.uptime_s), static_cast<unsigned long>(lost),
                         static_cast<unsigned long>(repeats), static_cast<unsigned long>(restarts));
  publish(ESPNOW_TOPIC, line, sizeof line, n, a.time_ns);
}

static void heartbeat() {
  // channel and bssid say which access point N1 is on: the dorm has several.
  char line[256];
  const int n = snprintf(line, sizeof line,
                         "uplink,node=n1 rssi=%di,channel=%di,bssid=\"%s\",wifi_ms=%lui,uptime=%lui,heap=%lui,"
                         "connects=%lui,espnow_rx=%lui,espnow_overflows=%lui",
                         WiFi.RSSI(), static_cast<int>(WiFi.channel()), WiFi.BSSIDstr().c_str(),
                         static_cast<unsigned long>(wifi_ms), static_cast<unsigned long>(millis() / 1000),
                         static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<unsigned long>(connects),
                         static_cast<unsigned long>(received), static_cast<unsigned long>(overflows));
  publish(UPLINK_TOPIC, line, sizeof line, n, now_ns());
}

void setup() {
  Serial.begin(115200);
  // With no program reading the port, each print would wait out a timeout
  // and stretch the loop: drop the output instead.
  Serial.setTxTimeoutMs(0);
  delay(2000);  // give the USB serial port time to appear on the host
  require_board(N1_MAC, "N1");

  WiFi.mode(WIFI_STA);
  // Modem sleep turns the radio off between beacons, and frames from N2 that
  // arrive meanwhile are lost. N1 is on USB, so it stays awake.
  WiFi.setSleep(false);
  // The default fast scan joins the first access point with the right name,
  // scanning from channel 1 up, however weak it is. Scan every channel, so
  // the strongest one wins.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  const uint32_t wifi_start = millis();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print('.');
  }
  wifi_ms = millis() - wifi_start;
  Serial.printf(" connected: %s, RSSI %d dBm, channel %d\n",
                WiFi.localIP().toString().c_str(), WiFi.RSSI(), static_cast<int>(WiFi.channel()));

  configTime(0, 0, "pool.ntp.org");

  arrivals = xQueueCreate(16, sizeof(Arrival));
  // ESP-NOW listens on the channel the access point gave the radio.
  if (esp_now_init() != ESP_OK) {
    Serial.println("esp_now_init failed");
    for (;;) delay(1000);
  }
  esp_now_register_recv_cb(on_received);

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
  static uint32_t last_heartbeat = 0;
  Arrival a;
  if (xQueueReceive(arrivals, &a, pdMS_TO_TICKS(100)) == pdTRUE) forward(a);
  if (millis() - last_heartbeat >= HEARTBEAT_MS) {
    last_heartbeat = millis();
    heartbeat();
  }
}
