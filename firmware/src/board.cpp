// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "board.h"

#include <Arduino.h>
#include <driver/usb_serial_jtag.h>
#include <esp_system.h>

#include "node.h"

constexpr int SAMPLES = 16;              // averaged per reading
constexpr uint32_t USB_PRESENT_MV = 1250;  // at the pin: ~2450 on USB, 0 on battery

static uint32_t pin_mv(uint8_t pin) {
  uint32_t sum = 0;
  for (int i = 0; i < SAMPLES; i++) sum += analogReadMilliVolts(pin);
  return sum / SAMPLES;
}

uint16_t battery_mv() { return static_cast<uint16_t>(2 * pin_mv(D0)); }

bool on_usb() {
  const Node *self = find_self();
  if (self != nullptr && self->role == Role::n3) return usb_serial_jtag_is_connected();
  return pin_mv(D1) >= USB_PRESENT_MV;
}

const char *reset_name(uint8_t reason) {
  switch (static_cast<esp_reset_reason_t>(reason)) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_EXT: return "external";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "interrupt_watchdog";
    case ESP_RST_TASK_WDT: return "task_watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_DEEPSLEEP: return "deepsleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_USB: return "usb";
    case ESP_RST_JTAG: return "jtag";
    default: return "other";
  }
}
