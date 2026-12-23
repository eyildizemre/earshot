// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// N3, the door (docs/decisions.md D21). It deep-sleeps and
// wakes on the reed, on the opposite of the door's current level, so opening
// and closing are both caught, and every 3 hours for a heartbeat: over the
// break the door may not move for weeks, and without one "closed" and "dead"
// look the same. Each wake sends the door's state at once; N1 stamps it.
// While a USB host is connected it stays awake and polls the door instead,
// so it can be flashed and provisioned. Only a power-on or a reset looks for
// a host: to work on N3 over USB, plug it in and press reset.

#include <Arduino.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <time.h>

#include "board.h"
#include "leaf.h"
#include "ota.h"
#include "power.h"
#include "roles.h"

// HIGH with the door open, LOW closed. Only ever an input: a closed reed
// shorts D1 to GND.
constexpr gpio_num_t REED = static_cast<gpio_num_t>(D1);
constexpr time_t HEARTBEAT_S = 3 * 3600;
constexpr uint32_t ANSWER_WAIT_MS = 300;
constexpr uint32_t REED_SETTLE_MS = 50;
constexpr uint32_t USB_WAIT_MS = 4000;  // after a reset the host takes a few seconds to see the board again
constexpr uint32_t STATUS_MS = 10000;   // awake on USB: a report this often keeps N1's answers coming
// The USB check watches the host's start-of-frame packets and can read
// "unplugged" for a moment on a healthy link: N3 sleeps only after USB has
// been gone this long.
constexpr uint32_t USB_GONE_MS = 3000;

// Kept through deep sleep. The RTC keeps time(), too.
RTC_DATA_ATTR static uint8_t n1_channel = 0;  // 0: not known yet
RTC_DATA_ATTR static time_t next_heartbeat = 0;

static bool door_open() { return digitalRead(D1) == HIGH; }

// The reed bounces for a few milliseconds when the door moves. After a wake
// the boot outlasts that; awake, a new state counts once it has held.
static bool settled_door_open() {
  bool open = door_open();
  for (uint32_t since = millis(); millis() - since < REED_SETTLE_MS;) {
    if (door_open() != open) {
      open = !open;
      since = millis();
    }
  }
  return open;
}

static bool reported_open = false;  // the state N3 last sent

// Sends a report and waits briefly for N1's answer, which confirms this
// version and may carry an update.
static void send_report(bool door_event) {
  Report report = {};
  reported_open = door_open();
  report.door = reported_open ? 1 : 0;
  report.door_event = door_event ? 1 : 0;
  bool sent = leaf_send(report);
  if (!sent && leaf_search_channel()) sent = leaf_send(report);
  if (!sent) return;
  n1_channel = leaf_channel();
  const uint32_t start = millis();
  while (!leaf_take_answers() && millis() - start < ANSWER_WAIT_MS) delay(5);
}

static void deep_sleep() {
  // A change while N3 was awake woke nothing: send the state it sleeps on.
  for (int i = 0; i < 3 && door_open() != reported_open; i++) send_report(true);
  // A low cell stops watching the door until it is charged.
  if (battery_low()) power_sleep(Sleep::low_battery, LOW_BATTERY_CHECK_S);
  const time_t now = time(nullptr);
  if (next_heartbeat <= now) next_heartbeat = now + HEARTBEAT_S;
  esp_sleep_enable_ext0_wakeup(REED, reported_open ? 0 : 1);  // wake on the opposite level
  rtc_gpio_pullup_dis(REED);  // the board's 1M pull-up does it
  rtc_gpio_pulldown_dis(REED);
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(next_heartbeat - now) * 1000000ULL);
  esp_deep_sleep_start();
}

static bool usb_host_within(uint32_t ms) {
  const uint32_t start = millis();
  while (!on_usb() && millis() - start < ms) delay(10);
  return on_usb();
}

void n3_setup(const Node &self, const Secrets &secrets) {
  rtc_gpio_deinit(REED);  // after an ext0 wake the pin still belongs to the RTC
  pinMode(D1, INPUT);
  const time_t now = time(nullptr);
  if (next_heartbeat == 0 || now >= next_heartbeat) next_heartbeat = now + HEARTBEAT_S;

  leaf_begin(self, secrets);
  if (n1_channel != 0) {
    leaf_set_channel(n1_channel);
  } else {
    leaf_search_channel();
  }
  send_report(true);  // every wake is an edge, a heartbeat or a power-on

  // Waiting for a host keeps the radio on for seconds, and every door movement
  // is a wake: after one N3 goes straight back to sleep, unless USB is already
  // there. A new version must confirm before its first deep sleep: waking
  // counts as a reset, and an unconfirmed version would roll back. Until then
  // N3 stays awake and keeps asking, like on USB.
  const bool from_sleep = esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED;
  const bool on_host = from_sleep ? on_usb() : usb_host_within(USB_WAIT_MS);
  if (!on_host && !ota_unconfirmed()) deep_sleep();
}

void n3_loop() {
  static bool was_open = door_open();
  static uint32_t last_sent = millis();
  bool open = door_open();
  if (open != was_open) open = settled_door_open();
  const bool heartbeat = time(nullptr) >= next_heartbeat;
  if (open != was_open || heartbeat) {
    was_open = open;
    if (heartbeat) next_heartbeat = time(nullptr) + HEARTBEAT_S;
    send_report(true);
    last_sent = millis();
  } else if (millis() - last_sent >= STATUS_MS) {
    send_report(false);
    last_sent = millis();
  }
  leaf_take_answers();

  static uint32_t usb_seen_ms = millis();
  if (on_usb()) usb_seen_ms = millis();
  if (millis() - usb_seen_ms >= USB_GONE_MS && !ota_unconfirmed()) deep_sleep();
}
