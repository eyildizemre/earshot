// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "power.h"

#include <Arduino.h>
#include <esp_sleep.h>

#include "board.h"

// Kept through deep sleep; reset to `none` on any other boot.
RTC_DATA_ATTR static Sleep slept_for = Sleep::none;
static Sleep woke_from = Sleep::none;

void power_sleep(Sleep why, uint32_t seconds) {
  slept_for = why;
  Serial.printf("power: sleeping %lu s\n", static_cast<unsigned long>(seconds));
  delay(50);
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(seconds) * 1000000ULL);
  esp_deep_sleep_start();
}

bool battery_low() { return !on_usb() && battery_mv() < BATTERY_LOW_MV; }

void power_check_at_boot() {
  woke_from = slept_for;
  slept_for = Sleep::none;
  if (woke_from == Sleep::low_battery && !on_usb() && battery_mv() < BATTERY_RESUME_MV) {
    power_sleep(Sleep::low_battery, LOW_BATTERY_CHECK_S);
  }
  if (woke_from == Sleep::power_cut && !on_usb()) power_sleep(Sleep::power_cut, POWER_CUT_CHECK_S);
}

Sleep power_woke_from() { return woke_from; }
