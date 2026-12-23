// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// Batteries and power cuts (docs/decisions.md D14, D25).
//
// Below BATTERY_LOW_MV a node on battery sleeps: lower, a cell loses health
// and the board's 3.3 V regulator can no longer hold its output. It wakes
// now and then and carries on once USB is back or the cell is above
// BATTERY_RESUME_MV again.
//
// In a power cut N1 runs on its LiPo and N2 on its 18650, and they go on
// detecting: only the server is out of reach. When N1's cell runs low, N1
// tells N2 to sleep, then sleeps itself until the power returns.

#pragma once

#include <stdint.h>

constexpr uint16_t BATTERY_LOW_MV = 3300;
constexpr uint16_t BATTERY_RESUME_MV = 3500;
constexpr uint32_t LOW_BATTERY_CHECK_S = 30 * 60;
constexpr uint32_t POWER_CUT_CHECK_S = 60;  // N1: how soon it notices the power is back
constexpr uint32_t WAIT_FOR_N1_S = 10 * 60;  // N2: how often it asks N1 whether to go on

enum class Sleep : uint8_t {
  none,
  low_battery,  // any node: waits for USB or a recharged cell
  power_cut,    // N1: waits for the power to return
  wait_for_n1,  // N2: told to sleep by N1, or N1 went silent
};

// At boot, before anything else: a node that slept for a reason that still
// holds goes back to sleep.
void power_check_at_boot();

// Why the node slept before this boot.
Sleep power_woke_from();

// Deep sleep, waking only on the timer.
[[noreturn]] void power_sleep(Sleep why, uint32_t seconds);

bool battery_low();
