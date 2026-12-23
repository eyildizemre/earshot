// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// N1's messages for the server, kept in PSRAM until the broker acknowledges
// them, so an outage of about six hours loses nothing; past that the oldest go
// first. Each message is one node's lines for earshot/<node>. Bands are kept
// as levels and written out as lines when sent.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "audio.h"
#include "node.h"

struct BandsBlock {
  int64_t first_ns;  // start of the first frame, Unix nanoseconds
  uint32_t seq;      // the first frame's counter
  uint8_t frames;
  int16_t level[FRAME_RATE][BAND_COUNT];
  uint8_t cut_ms[FRAME_RATE];
};

bool outbox_begin();
void outbox_add_bands(const Node &node, const BandsBlock &block);

// Complete lines of line protocol, newline-separated.
void outbox_add_lines(const Node &node, const char *lines);

// Messages not yet acknowledged.
size_t outbox_count();

// Sends the oldest message once the last one is acknowledged; call it from
// the loop.
void outbox_service();
