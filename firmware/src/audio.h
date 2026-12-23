// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// The microphone and the per-band levels a node sends: BAND_COUNT bands
// (bands.h) at FRAME_RATE frames a second. These two numbers are the privacy
// bound, chosen by the vocoder test and the frame-rate test
// (docs/decisions.md D7, D24, D28).

#pragma once

#include <stdint.h>

#include "bands.h"
#include "radio.h"

constexpr int FRAME_RATE = 5;
constexpr uint32_t FRAME_MS = 1000 / FRAME_RATE;
constexpr int16_t LEVEL_FLOOR = -1200;  // -120.0 dBFS: line protocol cannot carry -inf
static_assert(FRAME_MS <= 255, "cut_ms must fit a byte");

struct Frame {
  uint32_t seq;               // frames since boot
  uint32_t end_ms;            // millis() when its last sample arrived
  int16_t level[BAND_COUNT];  // dBFS in tenths
  // Milliseconds the radio's disturbance took out of the frame; the level is
  // the rest's. FRAME_MS: the whole frame was disturbed and its level is
  // left as measured.
  uint8_t cut_ms;
};

// Starts reading the microphone in a task of its own; with `radio_profile`
// it also gathers the profile below.
bool audio_begin(bool radio_profile);

// The next finished frame, if there is one.
bool audio_next(Frame &out);

// Around each radio mark: the two lowest bands' energy per 5 ms sub-block,
// from 50 ms before the mark's start to 150 ms after it, summed over the
// marks, both as measured and over the sub-blocks the cut keeps. Bins with
// a count of zero have no value.
constexpr int PROFILE_BANDS = 2;  // b125, b250
constexpr int PROFILE_BIN_MS = 5;
constexpr int PROFILE_BEFORE_MS = 50;
constexpr int PROFILE_BINS = 40;

struct RadioProfile {
  uint16_t marks[RADIO_KINDS];
  float raw[RADIO_KINDS][PROFILE_BANDS][PROFILE_BINS];
  uint16_t raw_n[RADIO_KINDS][PROFILE_BINS];
  float kept[RADIO_KINDS][PROFILE_BANDS][PROFILE_BINS];
  uint16_t kept_n[RADIO_KINDS][PROFILE_BINS];
};

// Hands over the profile gathered since the last call and starts anew.
void audio_take_profile(RadioProfile &out);
