// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// N1's place on the Wi-Fi network: joins it, comes back after a drop, and
// leaves a weak access point (docs/decisions.md D26, D32).

#pragma once

#include <stdint.h>

void wlan_begin(const char *ssid);

// Call it from loop().
void wlan_loop();

// Why the last connection ended (wifi_err_reason_t), 0 before the first drop.
// 8 is N1 leaving by itself.
uint8_t wlan_lost_reason();

// Drops the connection on the first call, and is true once N1 is back.
bool wlan_rehearse();
