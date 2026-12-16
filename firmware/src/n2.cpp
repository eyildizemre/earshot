#include <Arduino.h>
#include <string.h>

#include "audio.h"
#include "leaf.h"
#include "roles.h"

constexpr uint32_t REPORT_MS = 2000;  // the longest gap between reports, frames or not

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
  pending.frames++;
  last_end_ms = frame.end_ms;
  if (pending.frames == FRAME_RATE) send_pending();
}

void n2_setup(const Secrets &secrets) {
  leaf_begin(secrets, true);
  if (!audio_begin()) Serial.println("audio: I2S setup failed");
  leaf_search_channel();
}

void n2_loop() {
  Frame frame;
  while (audio_next(frame)) take_frame(frame);
  // Without frames the report still goes out: N1's answer carries updates
  // and confirms this version.
  if (millis() - last_sent_ms >= REPORT_MS) send_pending();
  leaf_take_answers();
}
