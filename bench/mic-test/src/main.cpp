// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// INMP441 bench test: reads the microphone over I2S and prints its level
// ten times a second, so speaking or clapping near it should move the bar.
// Sending 'r' over serial streams a short raw recording instead; record.py
// on the host saves it as a WAV file, to check by ear that the audio is clean.
//
// Wiring: SCK -> D8, WS -> D9, SD -> D10, VDD -> 3V3, GND -> GND,
// L/R -> GND (left slot).

#include <Arduino.h>
#include <ESP_I2S.h>
#include <math.h>

constexpr int8_t PIN_SCK = D8;
constexpr int8_t PIN_WS = D9;
constexpr int8_t PIN_SD = D10;

constexpr uint32_t SAMPLE_RATE = 16000;
constexpr size_t FRAME = SAMPLE_RATE / 10;  // 100 ms per report
constexpr double FULL_SCALE = 8388608.0;    // 2^23: INMP441 samples are 24-bit
constexpr uint32_t RECORD_SECONDS = 5;      // must match record.py

I2SClass i2s;
int32_t buf[FRAME];
int16_t pcm[FRAME];

static double to_dbfs(double v) { return 20.0 * log10(v / FULL_SCALE); }

// Streams RECORD_SECONDS of 16-bit little-endian PCM after a "REC" marker line.
static void record() {
  Serial.print("REC\n");
  size_t left = SAMPLE_RATE * RECORD_SECONDS;
  while (left > 0) {
    const size_t want = left < FRAME ? left : FRAME;
    const size_t n = i2s.readBytes(reinterpret_cast<char *>(buf), want * sizeof(int32_t)) / sizeof(int32_t);
    for (size_t i = 0; i < n; i++) pcm[i] = buf[i] >> 16;  // top 16 of the 24 bits
    Serial.write(reinterpret_cast<const uint8_t *>(pcm), n * sizeof(int16_t));
    left -= n;
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);  // give the USB serial port time to appear on the host

  // bclk, ws, dout (unused), din
  i2s.setPins(PIN_SCK, PIN_WS, -1, PIN_SD);
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT,
                 I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    Serial.println("I2S init failed");
    while (true) delay(1000);
  }
  // After its clock starts the INMP441 sends zeros, then drifts for a few seconds; skip 3 s.
  for (int i = 0; i < 30; i++) i2s.readBytes(reinterpret_cast<char *>(buf), sizeof(buf));
  Serial.println("mic-test: speak or clap near the microphone (send r to record)");
}

void loop() {
  if (Serial.available() && Serial.read() == 'r') {
    record();
    return;
  }

  size_t n = i2s.readBytes(reinterpret_cast<char *>(buf), sizeof(buf)) / sizeof(int32_t);
  if (n == 0) {
    Serial.println("no samples from I2S");
    return;
  }

  // The 24-bit sample sits in the top bits of each 32-bit word.
  double sum = 0;
  for (size_t i = 0; i < n; i++) sum += buf[i] >> 8;
  const double mean = sum / n;  // DC offset, removed below

  double sq = 0, peak = 0;
  for (size_t i = 0; i < n; i++) {
    const double v = (buf[i] >> 8) - mean;
    sq += v * v;
    peak = fmax(peak, fabs(v));
  }
  const double rms = sqrt(sq / n);

  if (rms == 0) {
    // Every sample identical: usually SD, SCK or WS not connected.
    Serial.printf("flat signal (raw %ld): check SD/SCK/WS wiring\n", (long)(buf[0] >> 8));
    return;
  }

  const double rms_db = to_dbfs(rms);
  const double peak_db = to_dbfs(peak);
  // Bar from -90 dBFS (empty) to -20 dBFS (full), 2 dB per mark.
  int marks = (int)((rms_db + 90.0) / 2.0);
  marks = marks < 0 ? 0 : (marks > 35 ? 35 : marks);
  char bar[36];
  memset(bar, '#', marks);
  bar[marks] = '\0';
  Serial.printf("rms %6.1f dBFS  peak %6.1f dBFS  |%-35s|\n", rms_db, peak_db, bar);
}
