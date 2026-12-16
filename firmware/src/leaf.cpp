#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <string.h>

#include "audio.h"
#include "board.h"
#include "link.h"
#include "ota.h"
#include "roles.h"
#include "version.h"

constexpr uint32_t REPORT_MS = 2000;  // the longest gap between reports, frames or not
constexpr int FAILS_BEFORE_SEARCH = 3;
constexpr uint32_t WIFI_JOIN_TIMEOUT_MS = 30000;
constexpr uint32_t LED_STALE_MS = 10000;  // without N1's answers the verdict is stale: LED off
constexpr uint8_t LED_PIN = D3;

static const Secrets *keys = nullptr;
static Report pending = {};      // frames collected for the next report
static uint32_t last_end_ms = 0;  // when the last frame in pending ended
static uint32_t last_sent_ms = 0;
static int fails_in_row = 0;
static bool has_led = false;
static uint32_t last_answer_ms = 0;

static void fill_status(Report &report) {
  report.format = REPORT_FORMAT;
  report.bands = BAND_COUNT;
  report.uptime_s = millis() / 1000;
  report.battery_mv = battery_mv();
  report.usb = on_usb();
  report.reset = static_cast<uint8_t>(esp_reset_reason());
  strlcpy(report.fw, FW_VERSION, sizeof report.fw);
  strlcpy(report.ota_failed, ota_failed(), sizeof report.ota_failed);
}

static bool send(Report &report) {
  fill_status(report);
  report.age_ms = report.frames > 0 ? static_cast<uint16_t>(millis() - last_end_ms) : 0;
  last_sent_ms = millis();
  return link_send(Role::n1, &report, sizeof report);
}

static bool probe(uint8_t channel) {
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  Report empty = {};
  return send(empty);
}

// ESP-NOW works only when both radios sit on the same channel, and N1's is
// that of whichever access point it joined. Try the channels the network is
// heard on first, then all of them: a power cut takes the router down, not N1.
static void search_channel() {
  const int found = WiFi.scanNetworks(false, false, false, 120, 0, keys->wifi_ssid);
  for (int i = 0; i < found; i++) {
    const uint8_t channel = WiFi.channel(i);
    if (probe(channel)) {
      Serial.printf("esp-now: N1 answered on channel %u\n", channel);
      WiFi.scanDelete();
      return;
    }
  }
  WiFi.scanDelete();
  for (uint8_t channel = 1; channel <= 13; channel++) {
    if (probe(channel)) {
      Serial.printf("esp-now: N1 answered on channel %u\n", channel);
      return;
    }
  }
  Serial.println("esp-now: N1 did not answer on any channel");
}

// A report is sent once, lost or not: a lost one shows as a gap in seq.
static void send_pending() {
  if (send(pending)) {
    fails_in_row = 0;
  } else if (++fails_in_row >= FAILS_BEFORE_SEARCH) {
    fails_in_row = 0;
    search_channel();
  }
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

// Leaves the ESP-NOW channel for the access point's, and returns only if the
// update failed.
static void install_over_wifi(const Release &release) {
  Serial.printf("ota: %s announced, joining Wi-Fi\n", release.version);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.begin(keys->wifi_ssid);
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_JOIN_TIMEOUT_MS) delay(100);
  if (WiFi.status() == WL_CONNECTED) {
    ota_install(release);
  } else {
    Serial.println("ota: could not join Wi-Fi");
  }
  WiFi.disconnect();
  search_channel();
}

static void on_answer(const Answer &answer) {
  ota_confirm();  // N1 answered: this version works
  last_answer_ms = millis();
  if (has_led) digitalWrite(LED_PIN, answer.led ? HIGH : LOW);
  Release release = {};
  memcpy(release.version, answer.ota_version, sizeof release.version);
  release.version[sizeof release.version - 1] = '\0';
  memcpy(release.sha256, answer.ota_sha256, sizeof release.sha256);
  if (ota_wanted(release)) install_over_wifi(release);
}

void leaf_setup(const Node &self, const Secrets &secrets) {
  keys = &secrets;
  WiFi.mode(WIFI_STA);  // the radio on, no network joined
  if (!link_begin(secrets) || !link_add_peer(Role::n1, secrets)) Serial.println("esp-now: setup failed");
  if (self.role == Role::n2) {
    has_led = true;
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);
    if (!audio_begin()) Serial.println("audio: I2S setup failed");
  }
  search_channel();
}

void leaf_loop() {
  Frame frame;
  while (audio_next(frame)) take_frame(frame);
  // Without frames (no microphone), the report still goes out once a second:
  // N1's answer carries updates and confirms this version.
  if (millis() - last_sent_ms >= REPORT_MS) send_pending();

  Packet packet;
  while (link_receive(packet)) {
    if (packet.from != Role::n1 || packet.len < sizeof(Answer)) continue;
    Answer answer;
    memcpy(&answer, packet.data, sizeof answer);
    on_answer(answer);
  }
  if (has_led && millis() - last_answer_ms >= LED_STALE_MS) digitalWrite(LED_PIN, LOW);
}
