// The microphone and the per-band levels a node sends: BAND_COUNT bands
// (bands.h) at FRAME_RATE frames a second. These two numbers are the privacy
// bound, chosen by the vocoder test (docs/scratch/firmware-design.md, s.1).

#pragma once

#include <stdint.h>

#include "bands.h"

constexpr int FRAME_RATE = 10;
constexpr uint32_t FRAME_MS = 1000 / FRAME_RATE;
constexpr int16_t LEVEL_FLOOR = -1200;  // -120.0 dBFS: line protocol cannot carry -inf

struct Frame {
  uint32_t seq;               // frames since boot
  uint32_t end_ms;            // millis() when its last sample arrived
  int16_t level[BAND_COUNT];  // dBFS in tenths
};

// Starts reading the microphone in a task of its own.
bool audio_begin();

// The next finished frame, if there is one.
bool audio_next(Frame &out);
