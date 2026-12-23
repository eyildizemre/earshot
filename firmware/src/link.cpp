// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "link.h"

#include <Arduino.h>
#include <esp_now.h>
#include <esp_timer.h>
#include <freertos/queue.h>
#include <string.h>

#include "radio.h"

constexpr uint32_t ACK_TIMEOUT_MS = 100;

static QueueHandle_t packets;
static volatile int send_status = -1;  // -1 while a packet is in flight
static volatile int64_t sent_us = 0;     // when the send callback came

static bool known_node(const uint8_t *mac, Role &role) {
  for (Role r : {Role::n1, Role::n2, Role::n3}) {
    if (memcmp(node_of(r).mac, mac, sizeof node_of(r).mac) == 0) {
      role = r;
      return true;
    }
  }
  return false;
}

// Runs in the Wi-Fi task: copy the packet out and return.
static void on_received(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  const int64_t now_us = esp_timer_get_time();
  radio_mark(RadioKind::rx, now_us, now_us);
  Packet packet;
  if (len <= 0 || len > static_cast<int>(sizeof packet.data)) return;
  if (!known_node(info->src_addr, packet.from)) return;
  packet.rssi = info->rx_ctrl->rssi;
  packet.at_ms = millis();
  packet.len = len;
  memcpy(packet.data, data, len);
  xQueueSend(packets, &packet, 0);  // dropped when the queue is full
}

static void on_sent(const esp_now_send_info_t *, esp_now_send_status_t status) {
  sent_us = esp_timer_get_time();
  send_status = status == ESP_NOW_SEND_SUCCESS ? 1 : 0;
}

bool link_begin(const Secrets &secrets) {
  packets = xQueueCreate(8, sizeof(Packet));
  return esp_now_init() == ESP_OK && esp_now_set_pmk(secrets.espnow_pmk) == ESP_OK &&
         esp_now_register_recv_cb(on_received) == ESP_OK && esp_now_register_send_cb(on_sent) == ESP_OK;
}

bool link_add_peer(Role peer, const Secrets &secrets) {
  esp_now_peer_info_t info = {};
  memcpy(info.peer_addr, node_of(peer).mac, sizeof info.peer_addr);
  info.channel = 0;  // whatever channel the radio is on
  info.ifidx = WIFI_IF_STA;
  info.encrypt = true;
  memcpy(info.lmk, secrets.espnow_lmk, sizeof info.lmk);
  return esp_now_add_peer(&info) == ESP_OK;
}

// The mark spans the send until its acknowledgement, or until the wait gives
// up on one.
bool link_send(Role to, const void *data, size_t len) {
  send_status = -1;
  const int64_t start_us = esp_timer_get_time();
  if (esp_now_send(node_of(to).mac, static_cast<const uint8_t *>(data), len) != ESP_OK) return false;
  const uint32_t start = millis();
  while (send_status < 0 && millis() - start < ACK_TIMEOUT_MS) delay(1);
  radio_mark(RadioKind::tx, start_us, send_status < 0 ? esp_timer_get_time() : sent_us);
  return send_status == 1;
}

bool link_receive(Packet &out) { return xQueueReceive(packets, &out, 0) == pdTRUE; }
