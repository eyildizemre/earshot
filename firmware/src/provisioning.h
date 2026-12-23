// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// The node's secrets live in NVS, never in the image, so an update can be
// served to anyone and N2 and N3 never hold the server password.
// provision.py writes them once over USB serial with these commands, one per
// line; every answer line starts with "prov ":
//   info               which node this is and which secrets it holds (never their values)
//   set <key> <value>  store one secret
//   restart            reboot, so the new secrets take effect

#pragma once

#include <stdint.h>

#include "node.h"

struct Secrets {
  char wifi_ssid[33];      // DormWiFi is open: the name is all it takes
  char mqtt_password[65];  // N1 only: the one node that talks to the server
  uint8_t espnow_pmk[16];
  uint8_t espnow_lmk[16];
};

// Loads what this node needs. Returns the first missing key's name, or
// nullptr when everything is there.
const char *load_secrets(const Node &self, Secrets &out);

// Answers provisioning commands from USB serial; call it from loop().
void serve_provisioning(const Node &self);
