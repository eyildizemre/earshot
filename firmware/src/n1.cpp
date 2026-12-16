#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <string.h>
#include <sys/time.h>

#include "audio.h"
#include "board.h"
#include "link.h"
#include "ota.h"
#include "outbox.h"
#include "roles.h"
#include "uplink.h"
#include "version.h"

constexpr uint32_t REACHABILITY_RETRY_MS = 30000;
constexpr uint32_t STATUS_MS = 60000;
constexpr time_t CLOCK_SET_AFTER = 1700000000;  // 2023: earlier means SNTP has not answered yet

static const Secrets *keys = nullptr;
static Release latest = {};  // the server's last announcement

// What N1 last heard from N2, for N2's status line.
static Report n2_report = {};
static int n2_rssi = 0;
static uint32_t n2_heard_ms = 0;
static bool n2_heard = false;

// Unix time in nanoseconds at a past millis(), or 0 while the clock is not set:
// nothing is stamped, so nothing is sent, before NTP has answered.
static int64_t wall_ns_at(uint32_t ms) {
  timeval now;
  gettimeofday(&now, nullptr);
  if (now.tv_sec <= CLOCK_SET_AFTER) return 0;
  const int64_t now_ns = static_cast<int64_t>(now.tv_sec) * 1000000000LL + static_cast<int64_t>(now.tv_usec) * 1000LL;
  return now_ns - static_cast<int64_t>(millis() - ms) * 1000000LL;
}

static void on_message(const Message &message) {
  if (strcmp(message.topic, "ota/latest") != 0) return;
  if (!ota_parse(message.payload, latest)) {
    latest = {};
    Serial.println("ota/latest: not a valid announcement, ignored");
    return;
  }
  Serial.printf("ota/latest: %s\n", latest.version);
}

// N2 and N3 hear of a version only once N1 runs it and has confirmed it, so a
// release that breaks N1 never reaches the others.
static Answer answer_for_leaf() {
  Answer answer = {};
  if (strcmp(latest.version, FW_VERSION) == 0 && !ota_unconfirmed()) {
    strlcpy(answer.ota_version, latest.version, sizeof answer.ota_version);
    memcpy(answer.ota_sha256, latest.sha256, sizeof answer.ota_sha256);
  }
  return answer;
}

static void take_report(const Packet &packet) {
  Report report;
  if (packet.len < sizeof report || packet.data[0] != REPORT_FORMAT) return;
  memcpy(&report, packet.data, sizeof report);
  report.fw[sizeof report.fw - 1] = '\0';
  report.ota_failed[sizeof report.ota_failed - 1] = '\0';
  if (packet.from == Role::n2) {
    n2_report = report;
    n2_rssi = packet.rssi;
    n2_heard_ms = packet.at_ms;
    n2_heard = true;
  }

  if (report.bands != BAND_COUNT || report.frames == 0 || report.frames > FRAME_RATE) return;
  const int64_t arrived_ns = wall_ns_at(packet.at_ms);
  if (arrived_ns == 0) return;
  BandsBlock block = {};
  block.seq = report.seq;
  block.frames = report.frames;
  block.first_ns = arrived_ns - (static_cast<int64_t>(report.age_ms) + report.frames * FRAME_MS) * 1000000LL;
  memcpy(block.level, report.level, sizeof block.level);
  outbox_add_bands(node_of(packet.from), block);
}

static void on_packet(const Packet &packet) {
  if (packet.from == Role::n1) return;
  const Answer answer = answer_for_leaf();
  link_send(packet.from, &answer, sizeof answer);
  take_report(packet);
}

// N1's own frames, a second's worth per message.
static void take_frame(const Frame &frame) {
  static BandsBlock block = {};
  if (block.frames > 0 && frame.seq != block.seq + block.frames) block.frames = 0;  // a gap: start over
  if (block.frames == 0) {
    block.seq = frame.seq;
    block.first_ns = wall_ns_at(frame.end_ms) - static_cast<int64_t>(FRAME_MS) * 1000000LL;
  }
  memcpy(block.level[block.frames], frame.level, sizeof frame.level);
  block.frames++;
  if (block.frames < FRAME_RATE) return;
  if (block.first_ns > 0) outbox_add_bands(node_of(Role::n1), block);
  block.frames = 0;
}

static void add_status() {
  const int64_t now_ns = wall_ns_at(millis());
  if (now_ns == 0) return;
  char lines[480];
  const Node &n1 = node_of(Role::n1);
  int n = snprintf(lines, sizeof lines,
                   "status,node=%s,area=%s battery_mv=%ui,usb=%s,rssi=%di,channel=%ui,bssid=\"%s\",uptime_s=%lui,"
                   "fw=\"%s\",reset=\"%s\",ota_failed=\"%s\",queued=%ui %lld\n",
                   n1.name, n1.area, battery_mv(), on_usb() ? "true" : "false", static_cast<int>(WiFi.RSSI()),
                   static_cast<unsigned>(WiFi.channel()), WiFi.BSSIDstr().c_str(),
                   static_cast<unsigned long>(millis() / 1000), FW_VERSION,
                   reset_name(esp_reset_reason()), ota_failed(),
                   static_cast<unsigned>(outbox_count()), static_cast<long long>(now_ns));
  if (n2_heard && millis() - n2_heard_ms < STATUS_MS && n > 0 && n < static_cast<int>(sizeof lines)) {
    const Node &n2 = node_of(Role::n2);
    const Report &r = n2_report;
    snprintf(lines + n, sizeof lines - n,
             "status,node=%s,area=%s battery_mv=%ui,usb=%s,rssi=%di,uptime_s=%lui,fw=\"%s\",reset=\"%s\","
             "ota_failed=\"%s\" %lld\n",
             n2.name, n2.area, r.battery_mv, r.usb ? "true" : "false", n2_rssi,
             static_cast<unsigned long>(r.uptime_s), r.fw, reset_name(r.reset), r.ota_failed,
             static_cast<long long>(wall_ns_at(n2_heard_ms)));
  }
  outbox_add_lines(n1, lines);
  Serial.print(lines);
}

static void confirm_when_working() {
  static bool checked = false;
  static uint32_t last_check = 0;
  if (!ota_unconfirmed() || !uplink_connected()) return;
  if (checked && millis() - last_check < REACHABILITY_RETRY_MS) return;
  checked = true;
  last_check = millis();
  if (ota_server_reachable()) {
    ota_confirm();
  } else {
    Serial.println("ota: update server not reachable yet");
  }
}

void n1_setup(const Secrets &secrets) {
  keys = &secrets;
  WiFi.mode(WIFI_STA);
  // Modem sleep turns the radio off between beacons, and ESP-NOW packets
  // that arrive meanwhile are lost. N1 is on USB, so it stays awake.
  WiFi.setSleep(false);
  // The default fast scan joins the first access point with the right name,
  // however weak. Scan every channel, so the strongest one wins.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setAutoReconnect(true);
  WiFi.begin(secrets.wifi_ssid);
  configTime(0, 0, "pool.ntp.org");

  if (!outbox_begin()) Serial.println("outbox: no PSRAM");
  if (!audio_begin()) Serial.println("audio: I2S setup failed");
  // ESP-NOW follows the channel of the access point N1 joins.
  if (!link_begin(secrets) || !link_add_peer(Role::n2, secrets) || !link_add_peer(Role::n3, secrets)) {
    Serial.println("esp-now: setup failed");
  }
}

void n1_loop() {
  // MQTT starts once Wi-Fi is up, and from then on reconnects on its own.
  static bool uplink_started = false;
  if (!uplink_started && WiFi.isConnected()) {
    uplink_begin(*keys);
    uplink_started = true;
  }

  Message message;
  while (uplink_receive(message)) on_message(message);
  Packet packet;
  while (link_receive(packet)) on_packet(packet);
  Frame frame;
  while (audio_next(frame)) take_frame(frame);

  static uint32_t last_status = 0;
  if (millis() - last_status >= STATUS_MS) {
    last_status = millis();
    add_status();
  }
  outbox_service();

  confirm_when_working();
  if (uplink_connected() && ota_wanted(latest)) ota_install(latest);
}
