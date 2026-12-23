// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "detect.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"

constexpr int WINDOW_MAX_S = 10;
constexpr int LAG_MAX = 2;
// Frames kept per node: the longest window, the lag, and the time N2's
// frames take to reach N1.
constexpr size_t HISTORY = (WINDOW_MAX_S + 4) * FRAME_RATE;
// The newest window ends this long ago, so N2's frames for it have arrived.
constexpr uint32_t SETTLE_MS = 1500;
// A band whose level hardly moves has no envelope to follow.
constexpr float MIN_SPREAD_DB = 0.3f;
constexpr int NEARMISS_MAX = 10;
constexpr int QUEUE = 8;
constexpr int ANSWER_DELAY_MAX_MS = 200;  // N3 waits 300 ms for an answer

// ---- Config ----

Config config_defaults() {
  Config c = {};
  c.version = 0;
  c.window_s = 3;
  c.lag = 1;
  c.hold = 3;
  c.nearmiss_k = 3;
  c.nearmiss_s = 30;
  c.min_diff_db = 12.0f;
  c.bands_min = (BAND_COUNT + 1) / 2;
  c.end_s = 5;
  c.led_s = 10;
  // The scale of the two-node bench log's broadband threshold; per-band
  // values come from the mounted boxes.
  for (float &r : c.r_min) r = 0.7f;
  c.answer_delay_ms = 0;
  return c;
}

template <typename T>
static bool read_field(JsonDocument &doc, const char *key, T &value, T low, T high) {
  if (doc[key].isNull()) return true;
  if (!doc[key].is<T>()) return false;
  value = doc[key].as<T>();
  return value >= low && value <= high;
}

bool config_parse(const char *json, Config &out) {
  JsonDocument doc;
  if (deserializeJson(doc, json) != DeserializationError::Ok) return false;
  Config c = config_defaults();
  if (!doc["version"].is<int>() || doc["version"].as<int>() < 1) return false;
  c.version = doc["version"];
  bool ok = read_field(doc, "window_s", c.window_s, 1, WINDOW_MAX_S) && read_field(doc, "lag", c.lag, 0, LAG_MAX) &&
            read_field(doc, "hold", c.hold, 1, 10) && read_field(doc, "nearmiss_k", c.nearmiss_k, 2, NEARMISS_MAX) &&
            read_field(doc, "nearmiss_s", c.nearmiss_s, 5, 300) &&
            read_field(doc, "min_diff_db", c.min_diff_db, 0.0f, 60.0f) &&
            read_field(doc, "bands_min", c.bands_min, 1, BAND_COUNT) && read_field(doc, "end_s", c.end_s, 1, 60) &&
            read_field(doc, "led_s", c.led_s, 0, 600) &&
            read_field(doc, "answer_delay_ms", c.answer_delay_ms, 0, ANSWER_DELAY_MAX_MS);
  // r_min: one number for every band, or one per band.
  JsonVariant r_min = doc["r_min"];
  if (r_min.is<float>()) {
    for (float &r : c.r_min) r = r_min.as<float>();
  } else if (r_min.is<JsonArray>()) {
    ok = ok && r_min.size() == BAND_COUNT;
    for (int b = 0; ok && b < BAND_COUNT; b++) {
      ok = r_min[b].is<float>();
      if (ok) c.r_min[b] = r_min[b].as<float>();
    }
  } else if (!r_min.isNull()) {
    ok = false;
  }
  for (float r : c.r_min) ok = ok && r >= 0.0f && r <= 1.0f;
  if (!ok) return false;
  out = c;
  return true;
}

void config_line(const Config &c, char *out, size_t size) {
  const Node &n1 = node_of(Role::n1);
  int n = snprintf(out, size,
                   "config,node=%s,area=%s version=%di,window_s=%di,lag=%di,hold=%di,nearmiss_k=%di,nearmiss_s=%di,"
                   "min_diff_db=%.1f,bands_min=%di,end_s=%di,led_s=%di,answer_delay_ms=%di",
                   n1.name, n1.area, c.version, c.window_s, c.lag, c.hold, c.nearmiss_k, c.nearmiss_s,
                   c.min_diff_db, c.bands_min, c.end_s, c.led_s, c.answer_delay_ms);
  for (int b = 0; b < BAND_COUNT && n > 0 && static_cast<size_t>(n) < size; b++) {
    n += snprintf(out + n, size - n, ",r_%s=%.2f", BAND_NAMES[b], c.r_min[b]);
  }
}

// ---- Frame history ----

struct Stamped {
  uint32_t end_ms;
  int16_t level[BAND_COUNT];
};

struct History {
  Stamped frame[HISTORY];
  size_t next = 0;
  size_t count = 0;
};

static Config config = config_defaults();
static History history[2];  // [0] N1, [1] N2

void detect_set_config(const Config &c) { config = c; }

void detect_add(Role node, uint32_t end_ms, const int16_t (&level)[BAND_COUNT]) {
  if (node == Role::n3) return;
  History &h = history[node == Role::n1 ? 0 : 1];
  Stamped &s = h.frame[h.next];
  s.end_ms = end_ms;
  memcpy(s.level, level, sizeof s.level);
  h.next = (h.next + 1) % HISTORY;
  if (h.count < HISTORY) h.count++;
}

static const Stamped &at(const History &h, size_t i) { return h.frame[(h.next + HISTORY - h.count + i) % HISTORY]; }

static int32_t ms_between(uint32_t from, uint32_t to) { return static_cast<int32_t>(to - from); }

// N2's frame that ended within half a frame of `end_ms`, if there is one.
static const Stamped *n2_frame_near(uint32_t end_ms) {
  const History &h = history[1];
  for (size_t i = 0; i < h.count; i++) {
    const Stamped &s = at(h, i);
    if (abs(ms_between(end_ms, s.end_ms)) <= static_cast<int32_t>(FRAME_MS / 2)) return &s;
  }
  return nullptr;
}

static float energy(int16_t tenths) { return powf(10.0f, tenths / 100.0f); }
static float to_db(double mean_energy) { return mean_energy > 0.0 ? 10.0f * log10f(mean_energy) : LEVEL_FLOOR / 10.0f; }

static float pearson(const float *x, const float *y, int n) {
  float mx = 0.0f, my = 0.0f;
  for (int i = 0; i < n; i++) {
    mx += x[i];
    my += y[i];
  }
  mx /= n;
  my /= n;
  float sxx = 0.0f, syy = 0.0f, sxy = 0.0f;
  for (int i = 0; i < n; i++) {
    sxx += (x[i] - mx) * (x[i] - mx);
    syy += (y[i] - my) * (y[i] - my);
    sxy += (x[i] - mx) * (y[i] - my);
  }
  const float floor = n * MIN_SPREAD_DB * MIN_SPREAD_DB;
  if (sxx < floor || syy < floor) return 0.0f;
  return sxy / sqrtf(sxx * syy);
}

// ---- One comparison ----

struct Comparison {
  bool match;
  Role source;
  uint32_t start_ms;  // the window's first frame's start
  uint32_t end_ms;    // its last frame's end
};

static Comparison compare(uint32_t now_ms) {
  Comparison c = {};
  const uint32_t window_end = now_ms - SETTLE_MS;
  const int frames = config.window_s * FRAME_RATE;
  c.start_ms = window_end - frames * FRAME_MS;  // until N1's own frames say better
  c.end_ms = window_end;

  // N1's frames in the window, oldest first.
  static const Stamped *own[WINDOW_MAX_S * FRAME_RATE];
  int n = 0;
  const History &h1 = history[0];
  for (size_t i = 0; i < h1.count && n < frames; i++) {
    const Stamped &s = at(h1, i);
    const int32_t before_end = ms_between(s.end_ms, window_end);
    if (before_end >= 0 && before_end < static_cast<int32_t>(frames * FRAME_MS)) own[n++] = &s;
  }
  if (n < frames) return c;  // N1's own frames are missing
  c.start_ms = own[0]->end_ms - FRAME_MS;
  c.end_ms = own[n - 1]->end_ms;

  // Each lag pairs N1's frame i with N2's frame `lag` frames later; the lag
  // with the most bands past their threshold wins.
  int best_passing = -1;
  float best_sum = 0.0f;
  bool best_pass[BAND_COUNT] = {};
  static float x[WINDOW_MAX_S * FRAME_RATE], y[WINDOW_MAX_S * FRAME_RATE];
  static const Stamped *other[WINDOW_MAX_S * FRAME_RATE];
  for (int lag = -config.lag; lag <= config.lag; lag++) {
    bool complete = true;
    for (int i = 0; i < n && complete; i++) {
      other[i] = n2_frame_near(own[i]->end_ms + lag * static_cast<int32_t>(FRAME_MS));
      complete = other[i] != nullptr;
    }
    if (!complete) continue;
    int passing = 0;
    float sum = 0.0f;
    bool pass[BAND_COUNT];
    for (int b = 0; b < BAND_COUNT; b++) {
      for (int i = 0; i < n; i++) {
        x[i] = own[i]->level[b] / 10.0f;
        y[i] = other[i]->level[b] / 10.0f;
      }
      const float r = pearson(x, y, n);
      pass[b] = r >= config.r_min[b];
      passing += pass[b];
      sum += r;
    }
    if (passing > best_passing || (passing == best_passing && sum > best_sum)) {
      best_passing = passing;
      best_sum = sum;
      memcpy(best_pass, pass, sizeof pass);
    }
  }
  if (best_passing < config.bands_min) return c;

  // The louder side is the source; about equally loud means a third source.
  double e1 = 0.0, e2 = 0.0;
  for (int i = 0; i < n; i++) {
    const Stamped *o = n2_frame_near(own[i]->end_ms);
    if (o == nullptr) continue;
    for (int b = 0; b < BAND_COUNT; b++) {
      if (!best_pass[b]) continue;
      e1 += energy(own[i]->level[b]);
      e2 += energy(o->level[b]);
    }
  }
  const float diff = to_db(e1) - to_db(e2);  // the means share their divisor
  if (fabsf(diff) < config.min_diff_db) return c;
  c.match = true;
  c.source = diff > 0 ? Role::n1 : Role::n2;
  return c;
}

// ---- Events, one track per direction ----

struct Span {
  uint32_t start_ms, end_ms;
};

struct Track {
  int run = 0;  // consecutive matching comparisons
  uint32_t run_start_ms = 0;
  uint32_t last_match_ms = 0;  // the last matching window's end
  bool active = false;
  uint32_t start_ms = 0;
  bool led_after = false;
  uint32_t led_until_ms = 0;
  Span misses[NEARMISS_MAX];
  int miss_count = 0;
  // Energy sums over the event's frames, for its mean levels.
  double sum[2][BAND_COUNT] = {};
  int summed = 0;
  uint32_t summed_until_ms = 0;
};

static Track tracks[2];  // by source: [0] N1's area, [1] N2's area
static EventRecord queue[QUEUE];
static size_t queue_head = 0, queue_count = 0;

static void reset_sums(Track &t) {
  memset(t.sum, 0, sizeof t.sum);
  t.summed = 0;
}

// Adds the window's frames not added before.
static void accumulate(Track &t, const Comparison &c) {
  const uint32_t from = t.summed > 0 && ms_between(c.start_ms, t.summed_until_ms) > 0 ? t.summed_until_ms : c.start_ms;
  const History &h1 = history[0];
  for (size_t i = 0; i < h1.count; i++) {
    const Stamped &s = at(h1, i);
    if (ms_between(from, s.end_ms) <= 0 || ms_between(s.end_ms, c.end_ms) < 0) continue;
    const Stamped *o = n2_frame_near(s.end_ms);
    if (o == nullptr) continue;
    for (int b = 0; b < BAND_COUNT; b++) {
      t.sum[0][b] += energy(s.level[b]);
      t.sum[1][b] += energy(o->level[b]);
    }
    t.summed++;
  }
  t.summed_until_ms = c.end_ms;
}

static void emit(const Track &t, Role source, const char *rule, uint32_t start_ms, uint32_t end_ms) {
  EventRecord &e = queue[(queue_head + queue_count) % QUEUE];
  if (queue_count < QUEUE) {
    queue_count++;
  } else {
    queue_head = (queue_head + 1) % QUEUE;  // the caller fell behind: the oldest goes
  }
  e.from = source;
  e.rule = rule;
  e.cfg = config.version;
  e.start_ms = start_ms;
  e.end_ms = end_ms;
  for (int node = 0; node < 2; node++) {
    for (int b = 0; b < BAND_COUNT; b++) {
      e.level[node][b] = t.summed > 0 ? to_db(t.sum[node][b] / t.summed) : LEVEL_FLOOR / 10.0f;
    }
  }
}

static void light_led(Track &t, uint32_t now_ms) {
  t.led_after = true;
  t.led_until_ms = now_ms + config.led_s * 1000;
}

static void step(Track &t, Role source, bool matched, const Comparison &c, uint32_t now_ms) {
  if (matched) {
    if (t.run == 0) t.run_start_ms = c.start_ms;
    t.run++;
    t.last_match_ms = c.end_ms;
    accumulate(t, c);
    if (!t.active && t.run >= config.hold) {
      t.active = true;
      t.start_ms = t.run_start_ms;
      t.miss_count = 0;
      emit(t, source, "hold", t.start_ms, 0);
    }
    return;
  }

  const int run = t.run;
  t.run = 0;
  if (t.active) {
    if (ms_between(t.last_match_ms, c.end_ms) >= config.end_s * 1000) {
      emit(t, source, "hold", t.start_ms, t.last_match_ms);
      t.active = false;
      light_led(t, now_ms);
      reset_sums(t);
    }
    return;
  }

  // Near-misses older than the period no longer count.
  int kept = 0;
  for (int i = 0; i < t.miss_count; i++) {
    if (ms_between(t.misses[i].end_ms, c.end_ms) <= config.nearmiss_s * 1000) t.misses[kept++] = t.misses[i];
  }
  t.miss_count = kept;
  if (run > 0 && t.miss_count < NEARMISS_MAX) t.misses[t.miss_count++] = {t.run_start_ms, t.last_match_ms};
  if (t.miss_count >= config.nearmiss_k) {
    emit(t, source, "nearmiss", t.misses[0].start_ms, t.misses[t.miss_count - 1].end_ms);
    light_led(t, now_ms);
    t.miss_count = 0;
  }
  if (t.miss_count == 0) reset_sums(t);
}

void detect_tick(uint32_t now_ms) {
  const Comparison c = compare(now_ms);
  step(tracks[0], Role::n1, c.match && c.source == Role::n1, c, now_ms);
  step(tracks[1], Role::n2, c.match && c.source == Role::n2, c, now_ms);
}

bool detect_next_event(EventRecord &out) {
  if (queue_count == 0) return false;
  out = queue[queue_head];
  queue_head = (queue_head + 1) % QUEUE;
  queue_count--;
  return true;
}

bool detect_led(Role node, uint32_t now_ms) {
  if (node == Role::n3) return false;
  const Track &t = tracks[node == Role::n1 ? 0 : 1];
  return t.active || (t.led_after && ms_between(now_ms, t.led_until_ms) > 0);
}
