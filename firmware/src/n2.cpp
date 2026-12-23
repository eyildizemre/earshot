// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include <Arduino.h>
#include <string.h>

#include "audio.h"
#include "leaf.h"
#include "power.h"
#include "roles.h"

constexpr uint32_t REPORT_MS = 2000;  // the longest gap between reports, frames or not
constexpr uint32_t ANSWER_WAIT_MS = 300;
constexpr uint32_t BATTERY_CHECK_MS = 60000;
// N1 silent this long (it may have failed before telling N2 to sleep): N2
// sleeps on its own and asks again later.
constexpr uint32_t N1_SILENT_MS = 5 * 60 * 1000;

static Report pending = {};       // frames collected for the next report
static uint32_t last_end_ms = 0;  // when the last frame in pending ended
static uint32_t last_sent_ms = 0;

// A report is sent once, lost or not: a lost one shows as a gap in seq.
static void send_pending() {
  pending.door = DOOR_NONE;
  pending.age_ms = pending.frames > 0 ? static_cast<uint16_t>(millis() - last_end_ms) : 0;
  last_sent_ms = millis();
  leaf_send(pending);
  pending.frames = 0;
}

static void take_frame(const Frame &frame) {
  if (pending.frames > 0 && frame.seq != pending.seq + pending.frames) send_pending();  // a gap: frames must be consecutive
  if (pending.frames == 0) pending.seq = frame.seq;
  memcpy(pending.level[pending.frames], frame.level, sizeof frame.level);
  pending.cut_ms[pending.frames] = frame.cut_ms;
  pending.frames++;
  last_end_ms = frame.end_ms;
  if (pending.frames == FRAME_RATE) send_pending();
}

void n2_setup(const Node &self, const Secrets &secrets) {
  leaf_begin(self, secrets);
  const bool found = leaf_search_channel();
  if (power_woke_from() == Sleep::wait_for_n1) {
    // Asking N1 whether to go on: an answer that says sleep does not return.
    if (!found) power_sleep(Sleep::wait_for_n1, WAIT_FOR_N1_S);
    const uint32_t start = millis();
    while (!leaf_take_answers() && millis() - start < ANSWER_WAIT_MS) delay(5);
  }
  if (!audio_begin(false)) Serial.println("audio: I2S setup failed");
}

void n2_loop() {
  Frame frame;
  while (audio_next(frame)) take_frame(frame);
  // Without frames the report still goes out: N1's answer carries updates
  // and confirms this version.
  if (millis() - last_sent_ms >= REPORT_MS) send_pending();
  leaf_take_answers();

  static uint32_t last_check = 0;
  if (millis() - last_check >= BATTERY_CHECK_MS) {
    last_check = millis();
    if (battery_low()) power_sleep(Sleep::low_battery, LOW_BATTERY_CHECK_S);
  }
  if (millis() - leaf_last_answer_ms() >= N1_SILENT_MS) power_sleep(Sleep::wait_for_n1, WAIT_FOR_N1_S);
}
