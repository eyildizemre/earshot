// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// Detection on N1 (docs/decisions.md D8, D18, D19): whether one area's
// sound reaches the other node.
//
// Once a second N1 compares the last few seconds of both nodes' band levels:
// per band, how closely the two envelopes rise and fall together (Pearson's
// r, at a lag of up to a frame each way). Enough bands past their threshold
// make a match, provided one side is clearly louder: that side is the source.
// A match held for `hold` comparisons starts an event; so do `nearmiss_k`
// shorter runs within `nearmiss_s` seconds. An event's start is the start of
// its first matching window, so only the LED is late.
//
// All times are N1's millis(); the caller stamps the event lines.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bands.h"
#include "node.h"

struct Config {
  int version;  // 0: the built-in defaults
  int window_s;
  int lag;  // frames each way
  int hold;
  int nearmiss_k;
  int nearmiss_s;
  float min_diff_db;
  int bands_min;  // bands past their threshold for a match
  int end_s;      // an event ends after this long without a match
  int led_s;      // the LED stays lit this long after the event
  float r_min[BAND_COUNT];
  int answer_delay_ms;  // N1 answers N2 and N3 this long after a report (radio profile)
};

Config config_defaults();

// Reads the retained config/n1 JSON. Fields left out keep their default; any
// field out of range rejects the whole message.
bool config_parse(const char *json, Config &out);

// One `config` line, without its timestamp.
void config_line(const Config &config, char *out, size_t size);

struct EventRecord {
  Role from;  // n1: room1 reached the kitchen; n2: the kitchen reached room1
  const char *rule;  // "hold" or "nearmiss"
  int cfg;
  uint32_t start_ms;
  uint32_t end_ms;  // 0 while the event goes on
  float level[2][BAND_COUNT];  // [0] N1's, [1] N2's: dBFS over the event so far
};

void detect_set_config(const Config &config);
void detect_add(Role node, uint32_t end_ms, const int16_t (&level)[BAND_COUNT]);

// Compares once; call it once a second.
void detect_tick(uint32_t now_ms);

// Event starts and ends, as they happen.
bool detect_next_event(EventRecord &out);

// Whether this node's LED is lit: its area's sound reaches the other node.
bool detect_led(Role node, uint32_t now_ms);
