// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "uplink.h"

#include <Arduino.h>
#include <esp_crt_bundle.h>
#include <freertos/queue.h>
#include <mqtt_client.h>
#include <string.h>

constexpr char BROKER_URI[] = "wss://earshot-mqtt.eyildizemre.com:443/";
constexpr char USER[] = "n1";
constexpr int KEEPALIVE_S = 60;  // Cloudflare drops WebSockets idle for ~100 s
constexpr const char *SUBSCRIPTIONS[] = {"ota/latest", "config/n1"};

static esp_mqtt_client_handle_t mqtt;
static QueueHandle_t messages;
static volatile bool connected = false;
static volatile uint32_t connections = 0;
static volatile int last_acked = -1;

// Runs in the MQTT task: copy the message out and return.
static void on_mqtt(void *, esp_event_base_t, int32_t id, void *data) {
  const auto *event = static_cast<esp_mqtt_event_handle_t>(data);
  switch (static_cast<esp_mqtt_event_id_t>(id)) {
    case MQTT_EVENT_CONNECTED:
      connected = true;
      connections = connections + 1;
      for (const char *topic : SUBSCRIPTIONS) esp_mqtt_client_subscribe(mqtt, topic, 1);
      Serial.println("mqtt: connected");
      break;
    case MQTT_EVENT_DISCONNECTED:
      connected = false;
      Serial.println("mqtt: disconnected");
      break;
    case MQTT_EVENT_PUBLISHED:
      last_acked = event->msg_id;
      break;
    case MQTT_EVENT_DATA: {
      Message message;
      // A message in several parts is larger than any this node expects.
      if (event->topic_len >= static_cast<int>(sizeof message.topic) ||
          event->total_data_len >= static_cast<int>(sizeof message.payload)) {
        Serial.printf("mqtt: message of %d bytes on %.*s dropped\n", event->total_data_len, event->topic_len,
                      event->topic);
        break;
      }
      memcpy(message.topic, event->topic, event->topic_len);
      message.topic[event->topic_len] = '\0';
      memcpy(message.payload, event->data, event->data_len);
      message.payload[event->data_len] = '\0';
      xQueueSend(messages, &message, 0);
      break;
    }
    case MQTT_EVENT_ERROR:
      // connect code 5 means a wrong user or password
      Serial.printf("mqtt: error type %d, connect code %d, TLS error 0x%x\n", event->error_handle->error_type,
                    event->error_handle->connect_return_code, event->error_handle->esp_tls_last_esp_err);
      break;
    default:
      break;
  }
}

void uplink_begin(const Secrets &secrets) {
  messages = xQueueCreate(4, sizeof(Message));
  esp_mqtt_client_config_t config = {};
  config.broker.address.uri = BROKER_URI;
  config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
  config.credentials.username = USER;
  config.credentials.authentication.password = secrets.mqtt_password;
  config.session.keepalive = KEEPALIVE_S;
  config.buffer.size = 4096;  // a second of a node's lines in one message
  mqtt = esp_mqtt_client_init(&config);
  esp_mqtt_client_register_event(mqtt, MQTT_EVENT_ANY, on_mqtt, nullptr);
  esp_mqtt_client_start(mqtt);
}

bool uplink_connected() { return connected; }

uint32_t uplink_connection() { return connections; }

int uplink_publish(const char *topic, const char *payload) {
  return esp_mqtt_client_publish(mqtt, topic, payload, 0, 1, 0);
}

bool uplink_acked(int id) { return id >= 0 && last_acked == id; }

bool uplink_receive(Message &out) { return messages != nullptr && xQueueReceive(messages, &out, 0) == pdTRUE; }
