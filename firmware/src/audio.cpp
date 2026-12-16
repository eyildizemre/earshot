#include "audio.h"

#include <Arduino.h>
#include <ESP_I2S.h>
#include <dsps_biquad.h>
#include <freertos/queue.h>
#include <math.h>

// Wiring (docs/scratch/pin-map.md); L/R to GND puts the mic in the left slot.
constexpr int8_t PIN_SCK = D8;
constexpr int8_t PIN_WS = D9;
constexpr int8_t PIN_SD = D10;

constexpr uint32_t SAMPLE_RATE = 16000;
constexpr size_t HOP = SAMPLE_RATE / FRAME_RATE;  // samples per frame
constexpr float FULL_SCALE = 8388608.0f;          // 2^23: INMP441 samples are 24-bit
constexpr int SETTLE_FRAMES = 3 * FRAME_RATE;     // after its clock starts the INMP441 drifts for a few seconds
constexpr int QUEUE_FRAMES = 5 * FRAME_RATE;      // rides out a few seconds of a busy loop

static_assert(SAMPLE_RATE % FRAME_RATE == 0, "a frame must be a whole number of samples");

static I2SClass i2s;
static QueueHandle_t frames;
static int32_t raw[HOP];
static float samples[HOP];
static float work[2][HOP];  // each filter section writes into the one it does not read
static float state[BAND_COUNT][BAND_SECTIONS][2];

static int16_t level_tenths(float sum_squares) {
  const float rms = sqrtf(sum_squares / HOP);
  if (rms <= 0.0f) return LEVEL_FLOOR;
  const float tenths = roundf(200.0f * log10f(rms / FULL_SCALE));
  return tenths < LEVEL_FLOOR ? LEVEL_FLOOR : static_cast<int16_t>(tenths);
}

static bool read_hop() { return i2s.readBytes(reinterpret_cast<char *>(raw), sizeof raw) == sizeof raw; }

static void audio_task(void *) {
  for (int i = 0; i < SETTLE_FRAMES; i++) read_hop();
  Frame frame = {};
  for (;;) {
    if (!read_hop()) continue;
    frame.end_ms = millis();
    for (size_t i = 0; i < HOP; i++) samples[i] = static_cast<float>(raw[i] >> 8);  // 24 bits on top of 32

    for (int band = 0; band < BAND_COUNT; band++) {
      const float *input = samples;
      float *output = work[0];
      for (int section = 0; section < BAND_SECTIONS; section++) {
        dsps_biquad_f32(input, output, HOP, const_cast<float *>(BAND_SOS[band][section]), state[band][section]);
        input = output;
        output = output == work[0] ? work[1] : work[0];
      }
      float sum = 0.0f;
      for (size_t i = 0; i < HOP; i++) sum += input[i] * input[i];
      frame.level[band] = level_tenths(sum);
    }
    xQueueSend(frames, &frame, 0);  // dropped when full: the gap in seq shows it
    frame.seq = frame.seq + 1;
  }
}

bool audio_begin() {
  frames = xQueueCreate(QUEUE_FRAMES, sizeof(Frame));
  i2s.setPins(PIN_SCK, PIN_WS, -1, PIN_SD);  // bclk, ws, dout (unused), din
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    return false;
  }
  return xTaskCreatePinnedToCore(audio_task, "audio", 4096, nullptr, 3, nullptr, 1) == pdPASS;
}

bool audio_next(Frame &out) { return frames != nullptr && xQueueReceive(frames, &out, 0) == pdTRUE; }
