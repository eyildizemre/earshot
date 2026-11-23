// INMP441 bench test: reads the microphone over I2S and prints its level
// ten times a second, so speaking or clapping near it should move the bar.
//
// Wiring (docs/scratch/pin-map.md): SCK -> D8, WS -> D9, SD -> D10,
// VDD -> 3V3, GND -> GND, L/R -> GND (left slot).

#include <Arduino.h>
#include <ESP_I2S.h>
#include <math.h>

constexpr int8_t PIN_SCK = D8;
constexpr int8_t PIN_WS = D9;
constexpr int8_t PIN_SD = D10;

constexpr uint32_t SAMPLE_RATE = 16000;
constexpr size_t FRAME = SAMPLE_RATE / 10;  // 100 ms per report
constexpr double FULL_SCALE = 8388608.0;    // 2^23: INMP441 samples are 24-bit

I2SClass i2s;
int32_t buf[FRAME];

static double to_dbfs(double v) { return 20.0 * log10(v / FULL_SCALE); }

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
  Serial.println("mic-test: speak or clap near the microphone");
}

void loop() {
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
