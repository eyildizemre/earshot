// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// What a node reports about itself in its status line.

#pragma once

#include <stdint.h>

// The battery's voltage, from the divider on D0 that halves it.
uint16_t battery_mv();

// Whether the board is on USB. N1 and N2 read the divider on D1, about
// 2.5 V on USB and 0 V on battery. On N3, D1 is the door's reed, so N3 asks
// whether a USB host is connected.
bool on_usb();

// The cause of the last reset, as the status line names it.
const char *reset_name(uint8_t reason);
