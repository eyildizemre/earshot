// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "node.h"

#include <esp_mac.h>
#include <string.h>

// In the order of Role, so node_of() can index it.
static const Node NODES[] = {
    {Role::n1, "n1", "room1", {0x68, 0xee, 0x8f, 0x4b, 0xa8, 0xcc}},
    {Role::n2, "n2", "kitchen", {0x68, 0xee, 0x8f, 0x50, 0x6c, 0xec}},
    {Role::n3, "n3", "room1", {0x44, 0xbd, 0x8d, 0x76, 0x18, 0x18}},
};

const Node *find_self() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  for (const Node &node : NODES) {
    if (memcmp(node.mac, mac, sizeof mac) == 0) return &node;
  }
  return nullptr;
}

const Node &node_of(Role role) { return NODES[static_cast<int>(role)]; }
