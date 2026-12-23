// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "audio.h"

#include <Arduino.h>
#include <ESP_I2S.h>
#include <dsps_biquad.h>
#include <esp_timer.h>
#include <freertos/queue.h>
#include <math.h>
#include <string.h>

// The mic's wiring; its L/R to GND puts it in the left slot.
constexpr int8_t PIN_SCK = D8;
constexpr int8_t PIN_WS = D9;
constexpr int8_t PIN_SD = D10;

constexpr uint32_t SAMPLE_RATE = 16000;
constexpr size_t HOP = SAMPLE_RATE / FRAME_RATE;  // samples per frame
constexpr float FULL_SCALE = 8388608.0f;          // 2^23: INMP441 samples are 24-bit
constexpr int SETTLE_FRAMES = 3 * FRAME_RATE;     // after its clock starts the INMP441 drifts for a few seconds
constexpr int QUEUE_FRAMES = 5 * FRAME_RATE;      // rides out a few seconds of a busy loop

static_assert(SAMPLE_RATE % FRAME_RATE == 0, "a frame must be a whole number of samples");

// The radio's disturbance (docs/decisions.md D29) is left out in
// 5 ms sub-blocks: each one that overlaps a radio mark, from CUT_BEFORE
// before it to CUT_AFTER after it. The window covers the burst, the wait for
// the acknowledgement and the lowest band's ringing.
constexpr size_t SUB = SAMPLE_RATE * PROFILE_BIN_MS / 1000;
constexpr int SUBS = HOP / SUB;  // per frame
constexpr int64_t SUB_US = PROFILE_BIN_MS * 1000;
constexpr int64_t CUT_BEFORE_US = 5000;
constexpr int64_t CUT_AFTER_US = 50000;
static_assert(HOP % SUB == 0, "a frame must be a whole number of sub-blocks");

static I2SClass i2s;
static QueueHandle_t frames;
static int32_t raw[HOP];
static float samples[HOP];
static float work[2][HOP];  // each filter section writes into the one it does not read
static float state[BAND_COUNT][BAND_SECTIONS][2];

// ---- When each sample was taken ----

// Sample n, counted from the first read, was taken at anchor + n / SAMPLE_RATE
// on esp_timer's clock. A read returns once the DMA buffer holding its last
// sample is full: up to 15 ms after that sample, since the Arduino driver
// fills buffers of 240 samples. A read that ends on a buffer's end returns
// without that wait, and one does every few frames. So the anchor is the
// earliest (return time - time of the samples read) over the last reads; a
// moving minimum, which follows the slow drift between the two clocks.
constexpr int ANCHOR_READS = 10 * FRAME_RATE;

static int64_t samples_read = 0;
static int64_t anchor_us = 0;
static int64_t anchor_seen[ANCHOR_READS];
static int anchor_next = 0;
static int anchor_count = 0;

static int64_t samples_us(int64_t n) { return n * 1000000 / SAMPLE_RATE; }

static void note_read_return(int64_t now_us) {
  anchor_seen[anchor_next] = now_us - samples_us(samples_read);
  anchor_next = (anchor_next + 1) % ANCHOR_READS;
  if (anchor_count < ANCHOR_READS) anchor_count++;
  anchor_us = anchor_seen[0];
  for (int i = 1; i < anchor_count; i++) anchor_us = min(anchor_us, anchor_seen[i]);
}

static bool read_hop() {
  const size_t got = i2s.readBytes(reinterpret_cast<char *>(raw), sizeof raw);
  const int64_t now_us = esp_timer_get_time();
  samples_read += got / sizeof raw[0];
  if (got != sizeof raw) return false;
  note_read_return(now_us);
  return true;
}

// ---- The radio's profile ----

// The two lowest bands' energy per sub-block over the last few frames: a
// mark's profile spans PROFILE_BINS sub-blocks, and the frame that completes
// it can end up to a frame after it.
struct SubBlock {
  int64_t start_us;
  float energy[PROFILE_BANDS];
  bool cut;
};
constexpr int HISTORY_SUBS = PROFILE_BINS + 2 * SUBS;

static SubBlock history[HISTORY_SUBS];
static int history_next = 0;
static int history_count = 0;

static portMUX_TYPE profile_lock = portMUX_INITIALIZER_UNLOCKED;  // the loop takes the profile
static bool profiling = false;
static RadioProfile profile = {};
static uint32_t next_mark = 0;  // the id of the first mark not yet profiled

static const SubBlock &history_at(int i) {
  return history[(history_next + HISTORY_SUBS - history_count + i) % HISTORY_SUBS];
}

// Adds each mark whose profile the history now covers, in the order they came.
static void profile_marks(const RadioMark *marks, size_t count) {
  if (history_count == 0) return;
  const int64_t oldest_us = history_at(0).start_us;
  const int64_t newest_end_us = history_at(history_count - 1).start_us + SUB_US;
  portENTER_CRITICAL(&profile_lock);
  for (size_t m = 0; m < count; m++) {
    if (marks[m].id < next_mark) continue;
    const int64_t from_us = marks[m].start_us - PROFILE_BEFORE_MS * 1000;
    if (from_us + PROFILE_BINS * SUB_US > newest_end_us) break;  // not yet
    next_mark = marks[m].id + 1;
    if (from_us < oldest_us) continue;  // before the history
    const int kind = static_cast<int>(marks[m].kind);
    profile.marks[kind]++;
    for (int i = 0; i < history_count; i++) {
      const SubBlock &s = history_at(i);
      const int64_t offset_us = s.start_us - from_us;
      if (offset_us < 0 || offset_us >= PROFILE_BINS * SUB_US) continue;
      const int bin = static_cast<int>(offset_us / SUB_US);
      profile.raw_n[kind][bin]++;
      if (!s.cut) profile.kept_n[kind][bin]++;
      for (int b = 0; b < PROFILE_BANDS; b++) {
        profile.raw[kind][b][bin] += s.energy[b];
        if (!s.cut) profile.kept[kind][b][bin] += s.energy[b];
      }
    }
  }
  portEXIT_CRITICAL(&profile_lock);
}

void audio_take_profile(RadioProfile &out) {
  portENTER_CRITICAL(&profile_lock);
  out = profile;
  profile = {};
  portEXIT_CRITICAL(&profile_lock);
}

// ---- One frame ----

static int16_t level_tenths(float sum_squares, size_t count) {
  const float rms = sqrtf(sum_squares / count);
  if (rms <= 0.0f) return LEVEL_FLOOR;
  const float tenths = roundf(200.0f * log10f(rms / FULL_SCALE));
  return tenths < LEVEL_FLOOR ? LEVEL_FLOOR : static_cast<int16_t>(tenths);
}

// Which of the frame's sub-blocks the radio disturbed; returns how many.
static int find_cuts(const int64_t (&start_us)[SUBS], const RadioMark *marks, size_t count, bool (&cut)[SUBS]) {
  int total = 0;
  for (int k = 0; k < SUBS; k++) {
    cut[k] = false;
    for (size_t m = 0; m < count && !cut[k]; m++) {
      cut[k] = start_us[k] < marks[m].end_us + CUT_AFTER_US && start_us[k] + SUB_US > marks[m].start_us - CUT_BEFORE_US;
    }
    total += cut[k];
  }
  return total;
}

// The band filters run over the whole frame, so their state is untouched by
// the cut; only the mean square leaves the cut sub-blocks out.
static void measure(Frame &frame) {
  static float sub_sum[BAND_COUNT][SUBS];
  static int64_t start_us[SUBS];
  static RadioMark marks[RADIO_MARKS];
  static bool cut[SUBS];

  for (size_t i = 0; i < HOP; i++) samples[i] = static_cast<float>(raw[i] >> 8);  // 24 bits on top of 32
  for (int band = 0; band < BAND_COUNT; band++) {
    const float *input = samples;
    float *output = work[0];
    for (int section = 0; section < BAND_SECTIONS; section++) {
      dsps_biquad_f32(input, output, HOP, const_cast<float *>(BAND_SOS[band][section]), state[band][section]);
      input = output;
      output = output == work[0] ? work[1] : work[0];
    }
    for (int k = 0; k < SUBS; k++) {
      float sum = 0.0f;
      for (size_t i = k * SUB; i < (k + 1) * SUB; i++) sum += input[i] * input[i];
      sub_sum[band][k] = sum;
    }
  }

  const int64_t first = samples_read - HOP;
  for (int k = 0; k < SUBS; k++) start_us[k] = anchor_us + samples_us(first + static_cast<int64_t>(k) * SUB);
  const size_t mark_count = radio_marks(marks);
  const int cuts = find_cuts(start_us, marks, mark_count, cut);
  const bool keep_all = cuts == SUBS;  // nothing would be left
  for (int band = 0; band < BAND_COUNT; band++) {
    float sum = 0.0f;
    for (int k = 0; k < SUBS; k++) {
      if (keep_all || !cut[k]) sum += sub_sum[band][k];
    }
    frame.level[band] = level_tenths(sum, (keep_all ? SUBS : SUBS - cuts) * SUB);
  }
  frame.cut_ms = static_cast<uint8_t>(cuts * PROFILE_BIN_MS);

  for (int k = 0; k < SUBS; k++) {
    SubBlock &s = history[history_next];
    s.start_us = start_us[k];
    for (int b = 0; b < PROFILE_BANDS; b++) s.energy[b] = sub_sum[b][k];
    s.cut = cut[k];
    history_next = (history_next + 1) % HISTORY_SUBS;
    if (history_count < HISTORY_SUBS) history_count++;
  }
  if (profiling) profile_marks(marks, mark_count);
}

static void audio_task(void *) {
  for (int i = 0; i < SETTLE_FRAMES; i++) read_hop();
  Frame frame = {};
  for (;;) {
    if (!read_hop()) continue;
    frame.end_ms = millis();
    measure(frame);
    xQueueSend(frames, &frame, 0);  // dropped when full: the gap in seq shows it
    frame.seq = frame.seq + 1;
  }
}

bool audio_begin(bool radio_profile) {
  profiling = radio_profile;
  frames = xQueueCreate(QUEUE_FRAMES, sizeof(Frame));
  i2s.setPins(PIN_SCK, PIN_WS, -1, PIN_SD);  // bclk, ws, dout (unused), din
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    return false;
  }
  return xTaskCreatePinnedToCore(audio_task, "audio", 4096, nullptr, 3, nullptr, 1) == pdPASS;
}

bool audio_next(Frame &out) { return frames != nullptr && xQueueReceive(frames, &out, 0) == pdTRUE; }
