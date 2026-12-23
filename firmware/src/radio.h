// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// When this node's radio sent or received an ESP-NOW packet. The exchange
// disturbs the microphone's lowest bands for a few milliseconds, and the
// audio task leaves those moments out of its frames (audio.cpp).

#pragma once

#include <stddef.h>
#include <stdint.h>

enum class RadioKind : uint8_t { rx, tx };
constexpr int RADIO_KINDS = 2;

struct RadioMark {
  uint32_t id;  // counts every mark, so a reader knows which it has seen
  RadioKind kind;
  int64_t start_us;  // esp_timer_get_time()
  int64_t end_us;
};

constexpr size_t RADIO_MARKS = 16;  // the newest are kept

// Safe from any task.
void radio_mark(RadioKind kind, int64_t start_us, int64_t end_us);

// Copies the marks kept, oldest first; returns how many.
size_t radio_marks(RadioMark (&out)[RADIO_MARKS]);
