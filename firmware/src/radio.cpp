// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "radio.h"

#include <freertos/FreeRTOS.h>

// Written by the loop and the Wi-Fi task, read by the audio task on the
// other core.
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static RadioMark ring[RADIO_MARKS];
static uint32_t next_id = 0;

void radio_mark(RadioKind kind, int64_t start_us, int64_t end_us) {
  portENTER_CRITICAL(&lock);
  ring[next_id % RADIO_MARKS] = {next_id, kind, start_us, end_us};
  next_id++;
  portEXIT_CRITICAL(&lock);
}

size_t radio_marks(RadioMark (&out)[RADIO_MARKS]) {
  portENTER_CRITICAL(&lock);
  const uint32_t count = next_id < RADIO_MARKS ? next_id : RADIO_MARKS;
  for (uint32_t i = 0; i < count; i++) out[i] = ring[(next_id - count + i) % RADIO_MARKS];
  portEXIT_CRITICAL(&lock);
  return count;
}
