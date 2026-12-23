// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// IO bench test for N1 and N2: lights D3, D4 and D5 one at a time, one step
// every 3 s, so the LED colour on each pin can be noted, and on every step
// reads the dividers on D0 and D1, doubled back to the voltage at their top,
// to compare with a multimeter.
//
// Wiring:
//   D3, D4, D5 -> 220R -> one LED leg each; the longest leg (common cathode) -> GND
//   D0: battery divider midpoint (top -1M- D0 -1M- GND, 100 nF D0-GND)
//   D1: USB-presence divider midpoint (5V -1M- D1 -1M- GND)
// The battery divider's top may sit on 3V3 instead of the battery: the
// divider and the reading work the same.

#include <Arduino.h>

constexpr uint8_t LED_PINS[] = {D3, D4, D5};
constexpr const char *LED_NAMES[] = {"D3", "D4", "D5"};
constexpr uint32_t STEP_MS = 3000;
constexpr int SAMPLES = 16;  // averaged per reading

static unsigned long divider_top_mv(uint8_t pin) {
  uint32_t sum = 0;
  for (int i = 0; i < SAMPLES; i++) sum += analogReadMilliVolts(pin);
  return 2 * sum / SAMPLES;  // two equal resistors halve the voltage
}

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // with no program reading the port, drop the output
  delay(2000);               // give the USB serial port time to appear on the host
  for (uint8_t pin : LED_PINS) pinMode(pin, OUTPUT);
}

void loop() {
  static int step = 0;  // 0-2: that LED pin on, 3: all off
  for (int i = 0; i < 3; i++) digitalWrite(LED_PINS[i], i == step ? HIGH : LOW);
  Serial.printf("LED %-3s  battery divider top %4lu mV  USB divider top %4lu mV\n",
                step < 3 ? LED_NAMES[step] : "off", divider_top_mv(D0), divider_top_mv(D1));
  step = (step + 1) % 4;
  delay(STEP_MS);
}
