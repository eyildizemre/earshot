#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <sys/time.h>

#include <algorithm>

#include "audio.h"
#include "board.h"
#include "detect.h"
#include "link.h"
#include "ota.h"
#include "outbox.h"
#include "power.h"
#include "roles.h"
#include "uplink.h"
#include "version.h"

constexpr uint32_t REACHABILITY_RETRY_MS = 30000;
constexpr uint32_t STATUS_MS = 60000;
constexpr time_t CLOCK_SET_AFTER = 1700000000;  // 2023: earlier means SNTP has not answered yet
constexpr uint32_t TICK_MS = 1000;  // one comparison a second
constexpr uint8_t LED_PIN = D3;
constexpr uint32_t POWER_STEADY_MS = 3000;  // USB present or gone this long before it counts
constexpr uint32_t TELL_N2_MS = 10000;      // how long N1 keeps telling N2 to sleep before it sleeps
constexpr uint32_t RSSI_CHECK_MS = 60000;
constexpr int RSSI_WINDOW = 5;  // readings averaged before a scan
// In the dorm a weak access point averages -71 dBm or worse over five
// readings, the good one -70 or better.
constexpr int WEAK_MEAN_RSSI = -68;
constexpr int BETTER_BY_DB = 8;
constexpr uint32_t SCAN_MS_PER_CHANNEL = 120;  // about 1.5 s for all channels

static const Secrets *keys = nullptr;
static Release latest = {};  // the server's last announcement
// A power cut, kept through N1's own sleep: its start is written again when
// the power returns, since the outbox does not survive deep sleep.
RTC_DATA_ATTR static bool in_cut = false;
RTC_DATA_ATTR static int64_t cut_start_ns = 0;  // 0 when the clock was not set yet
static bool saving = false;  // N1's cell is low: N2 is told to sleep
static uint32_t saving_since = 0;
static bool outbox_ready = false;

static Config config = config_defaults();
static bool config_line_due = true;  // each config N1 loads is written once

// What N1 last heard from N2 and N3, for their status lines.
struct Heard {
  bool any;
  Report report;
  int rssi;
  uint32_t at_ms;
};
static Heard heard[3];  // by Role; N1's own entry stays unused

// Unix time in nanoseconds at a past millis(), or 0 while the clock is not set:
// nothing is stamped, so nothing is sent, before NTP has answered.
static int64_t wall_ns_at(uint32_t ms) {
  timeval now;
  gettimeofday(&now, nullptr);
  if (now.tv_sec <= CLOCK_SET_AFTER) return 0;
  const int64_t now_ns = static_cast<int64_t>(now.tv_sec) * 1000000000LL + static_cast<int64_t>(now.tv_usec) * 1000LL;
  return now_ns - static_cast<int64_t>(millis() - ms) * 1000000LL;
}

// An empty or missing config means the built-in defaults; an invalid one is
// ignored, and the config in use stays.
static void on_config(const char *json) {
  Config next = config_defaults();
  if (json[0] != '\0' && !config_parse(json, next)) {
    Serial.println("config/n1: invalid, ignored");
    return;
  }
  config = next;
  detect_set_config(config);
  config_line_due = true;
  Serial.printf("config/n1: version %d\n", config.version);
}

static void on_message(const Message &message) {
  if (strcmp(message.topic, "config/n1") == 0) {
    on_config(message.payload);
    return;
  }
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
  answer.led = detect_led(Role::n2, millis());
  answer.sleep_s = saving ? WAIT_FOR_N1_S : 0;
  if (strcmp(latest.version, FW_VERSION) == 0 && !ota_unconfirmed()) {
    strlcpy(answer.ota_version, latest.version, sizeof answer.ota_version);
    memcpy(answer.ota_sha256, latest.sha256, sizeof answer.ota_sha256);
  }
  return answer;
}

static void add_door(const Node &node, bool open, uint32_t at_ms) {
  const int64_t at_ns = wall_ns_at(at_ms);
  if (at_ns == 0) return;
  char line[96];
  snprintf(line, sizeof line, "door,node=%s,area=%s open=%s %lld\n", node.name, node.area, open ? "true" : "false",
           static_cast<long long>(at_ns));
  outbox_add_lines(node, line);
  Serial.print(line);
}

// From a node on another format only the status is read (link.h).
static void take_report(const Packet &packet) {
  if (packet.len < offsetof(Report, door) || packet.data[0] < OLDEST_REPORT_FORMAT) return;
  const bool current = packet.data[0] == REPORT_FORMAT && packet.len >= sizeof(Report);
  Report report = {};
  memcpy(&report, packet.data, current ? sizeof report : offsetof(Report, door));
  report.fw[sizeof report.fw - 1] = '\0';
  report.ota_failed[sizeof report.ota_failed - 1] = '\0';
  heard[static_cast<int>(packet.from)] = {true, report, packet.rssi, packet.at_ms};
  if (!current) return;
  if (report.door_event && report.door != DOOR_NONE) add_door(node_of(packet.from), report.door, packet.at_ms);

  if (report.bands != BAND_COUNT || report.frames == 0 || report.frames > FRAME_RATE) return;
  const uint32_t last_end_ms = packet.at_ms - report.age_ms;
  for (int i = 0; i < report.frames; i++) {
    detect_add(packet.from, last_end_ms - (report.frames - 1 - i) * FRAME_MS, report.level[i]);
  }
  const int64_t arrived_ns = wall_ns_at(packet.at_ms);
  if (arrived_ns == 0) return;
  BandsBlock block = {};
  block.seq = report.seq;
  block.frames = report.frames;
  block.first_ns = arrived_ns - (static_cast<int64_t>(report.age_ms) + report.frames * FRAME_MS) * 1000000LL;
  memcpy(block.level, report.level, sizeof block.level);
  memcpy(block.cut_ms, report.cut_ms, sizeof block.cut_ms);
  outbox_add_bands(node_of(packet.from), block);
}

static void on_packet(const Packet &packet) {
  if (packet.from == Role::n1) return;
  const Answer answer = answer_for_leaf();
  // Set for a while, the delay tells receiving from answering apart in the
  // radio profile.
  while (millis() - packet.at_ms < static_cast<uint32_t>(config.answer_delay_ms)) delay(1);
  link_send(packet.from, &answer, sizeof answer);
  take_report(packet);
}

// N1's own frames, a second's worth per message.
static void take_frame(const Frame &frame) {
  detect_add(Role::n1, frame.end_ms, frame.level);
  static BandsBlock block = {};
  if (block.frames > 0 && frame.seq != block.seq + block.frames) block.frames = 0;  // a gap: start over
  if (block.frames == 0) {
    block.seq = frame.seq;
    block.first_ns = wall_ns_at(frame.end_ms) - static_cast<int64_t>(FRAME_MS) * 1000000LL;
  }
  memcpy(block.level[block.frames], frame.level, sizeof frame.level);
  block.cut_ms[block.frames] = frame.cut_ms;
  block.frames++;
  if (block.frames < FRAME_RATE) return;
  if (block.first_ns > 0) outbox_add_bands(node_of(Role::n1), block);
  block.frames = 0;
}

static int status_line(char *out, size_t size, const Node &node, uint16_t battery, bool usb, int rssi,
                       uint32_t uptime_s, const char *fw, const char *reset, const char *failed, int64_t at_ns) {
  return snprintf(out, size,
                  "status,node=%s,area=%s battery_mv=%ui,usb=%s,rssi=%di,uptime_s=%lui,fw=\"%s\",reset=\"%s\","
                  "ota_failed=\"%s\" %lld\n",
                  node.name, node.area, battery, usb ? "true" : "false", rssi, static_cast<unsigned long>(uptime_s), fw,
                  reset, failed, static_cast<long long>(at_ns));
}

// N1's own status line, with what only N1 has (its access point and the
// messages waiting), then N2's and N3's from their last report within the
// minute.
static void add_status() {
  const int64_t now_ns = wall_ns_at(millis());
  if (now_ns == 0) return;
  char lines[640];
  const Node &n1 = node_of(Role::n1);
  int n = snprintf(lines, sizeof lines,
                   "status,node=%s,area=%s battery_mv=%ui,usb=%s,rssi=%di,channel=%ui,bssid=\"%s\",uptime_s=%lui,"
                   "fw=\"%s\",reset=\"%s\",ota_failed=\"%s\",queued=%ui %lld\n",
                   n1.name, n1.area, battery_mv(), on_usb() ? "true" : "false", static_cast<int>(WiFi.RSSI()),
                   static_cast<unsigned>(WiFi.channel()), WiFi.BSSIDstr().c_str(),
                   static_cast<unsigned long>(millis() / 1000), FW_VERSION, reset_name(esp_reset_reason()),
                   ota_failed(), static_cast<unsigned>(outbox_count()), static_cast<long long>(now_ns));
  for (Role role : {Role::n2, Role::n3}) {
    const Heard &h = heard[static_cast<int>(role)];
    if (!h.any || millis() - h.at_ms >= STATUS_MS || n <= 0 || n >= static_cast<int>(sizeof lines)) continue;
    const Report &r = h.report;
    n += status_line(lines + n, sizeof lines - n, node_of(role), r.battery_mv, r.usb, h.rssi, r.uptime_s, r.fw,
                     reset_name(r.reset), r.ota_failed, wall_ns_at(h.at_ms));
  }
  outbox_add_lines(n1, lines);
  Serial.print(lines);
}

// The median bin of what was measured, the profile's reference: the
// disturbance fills only a few of the bins.
static float median_bin(const float (&sum)[PROFILE_BINS], const uint16_t (&count)[PROFILE_BINS]) {
  float mean[PROFILE_BINS];
  int n = 0;
  for (int i = 0; i < PROFILE_BINS; i++) {
    if (count[i] > 0) mean[n++] = sum[i] / count[i];
  }
  if (n == 0) return 0.0f;
  std::nth_element(mean, mean + n / 2, mean + n);
  return mean[n / 2];
}

// N1's radio profile of the last minute (audio.h), one line per kind of mark
// and stage: `raw` as measured, `kept` over the sub-blocks the cut keeps.
// Each bin in dB over the median `raw` bin; a bin without sub-blocks stays
// empty:
//   radio,node=n1,area=room1,kind=rx,stage=raw marks=60i,b125="0.2,-0.1,...",b250="..." 1797370200000000000
static void add_radio_profile() {
  static RadioProfile p;
  audio_take_profile(p);
  const int64_t now_ns = wall_ns_at(millis());
  if (now_ns == 0) return;
  const Node &n1 = node_of(Role::n1);
  for (int kind = 0; kind < RADIO_KINDS; kind++) {
    if (p.marks[kind] == 0) continue;
    for (const bool raw : {true, false}) {
      const auto &sum = raw ? p.raw[kind] : p.kept[kind];
      const auto &count = raw ? p.raw_n[kind] : p.kept_n[kind];
      char line[640];
      int n = snprintf(line, sizeof line, "radio,node=%s,area=%s,kind=%s,stage=%s marks=%ui", n1.name, n1.area,
                       kind == static_cast<int>(RadioKind::rx) ? "rx" : "tx", raw ? "raw" : "kept", p.marks[kind]);
      for (int b = 0; b < PROFILE_BANDS && n > 0 && n < static_cast<int>(sizeof line); b++) {
        const float ref = median_bin(p.raw[kind][b], p.raw_n[kind]);
        n += snprintf(line + n, sizeof line - n, ",%s=\"", BAND_NAMES[b]);
        for (int i = 0; i < PROFILE_BINS && n > 0 && n < static_cast<int>(sizeof line); i++) {
          const char *sep = i > 0 ? "," : "";
          if (count[i] == 0 || ref <= 0.0f || sum[b][i] <= 0.0f) {
            n += snprintf(line + n, sizeof line - n, "%s", sep);
          } else {
            const float db = 10.0f * log10f(sum[b][i] / count[i] / ref);
            n += snprintf(line + n, sizeof line - n, "%s%.1f", sep, std::max(-99.9f, std::min(99.9f, db)));
          }
        }
        if (n > 0 && n < static_cast<int>(sizeof line)) n += snprintf(line + n, sizeof line - n, "\"");
      }
      if (n > 0 && n < static_cast<int>(sizeof line)) {
        snprintf(line + n, sizeof line - n, " %lld\n", static_cast<long long>(now_ns));
        outbox_add_lines(n1, line);
      }
    }
  }
}

// Written at the start and again at the end, with the same timestamp:
// InfluxDB merges the two into one point. The start's Unix time is kept for
// the end line: converting the same millis() again can come out a
// millisecond apart, which would make a second point with another id.
static void add_event(const EventRecord &e) {
  static uint32_t open_start_ms[2];
  static int64_t open_start_ns[2] = {0, 0};
  const int src = e.from == Role::n1 ? 0 : 1;
  int64_t start_ns = wall_ns_at(e.start_ms);
  if (e.end_ms == 0) {
    open_start_ms[src] = e.start_ms;
    open_start_ns[src] = start_ns;
  } else if (open_start_ns[src] != 0 && open_start_ms[src] == e.start_ms) {
    start_ns = open_start_ns[src];
    open_start_ns[src] = 0;
  }
  if (start_ns == 0) return;
  const Node &from = node_of(e.from);
  const Node &to = node_of(e.from == Role::n1 ? Role::n2 : Role::n1);
  char line[640];
  int n = snprintf(line, sizeof line, "event,by=n1,from=%s,to=%s id=\"ev-%s-%s-%lld\",rule=\"%s\",cfg=%di", from.area,
                   to.area, from.area, to.area, static_cast<long long>(start_ns / 1000000), e.rule, e.cfg);
  for (int b = 0; b < BAND_COUNT && n > 0 && n < static_cast<int>(sizeof line); b++) {
    n += snprintf(line + n, sizeof line - n, ",n2_%s=%.1f,n1_%s=%.1f,diff_%s=%.1f", BAND_NAMES[b], e.level[1][b],
                  BAND_NAMES[b], e.level[0][b], BAND_NAMES[b], e.level[src][b] - e.level[1 - src][b]);
  }
  if (e.end_ms != 0 && n > 0 && n < static_cast<int>(sizeof line)) {
    n += snprintf(line + n, sizeof line - n, ",end=%lldi", static_cast<long long>(wall_ns_at(e.end_ms)));
  }
  if (n > 0 && n < static_cast<int>(sizeof line)) snprintf(line + n, sizeof line - n, " %lld\n", static_cast<long long>(start_ns));
  outbox_add_lines(node_of(Role::n1), line);
  Serial.print(line);
}

static void add_config_line() {
  const int64_t now_ns = wall_ns_at(millis());
  if (now_ns == 0) return;
  char line[480];
  config_line(config, line, sizeof line);
  const size_t n = strlen(line);
  snprintf(line + n, sizeof line - n, " %lld\n", static_cast<long long>(now_ns));
  outbox_add_lines(node_of(Role::n1), line);
  config_line_due = false;
}

// The power as N1's USB adapter sees it:
//   power,node=n1,area=room1 mains=false 1797370200000000000
static void add_power(bool mains, int64_t at_ns) {
  if (at_ns == 0) return;
  const Node &n1 = node_of(Role::n1);
  char line[96];
  snprintf(line, sizeof line, "power,node=%s,area=%s mains=%s %lld\n", n1.name, n1.area, mains ? "true" : "false",
           static_cast<long long>(at_ns));
  outbox_add_lines(n1, line);
  Serial.print(line);
}

// A cut starts when USB has been gone for a few seconds and ends when it is
// back. Through a cut N1 and N2 go on detecting on their batteries; when
// N1's runs low it tells N2 to sleep, then sleeps itself until the power
// returns (power.h).
static void watch_power() {
  static bool usb = true;
  static uint32_t changed_ms = 0;
  const bool now_usb = on_usb();
  if (now_usb != usb) {
    usb = now_usb;
    changed_ms = millis();
  }
  if (millis() - changed_ms < POWER_STEADY_MS) return;

  if (!usb && !in_cut) {
    in_cut = true;
    cut_start_ns = wall_ns_at(changed_ms);
    add_power(false, cut_start_ns);
    Serial.println("power: cut");
  } else if (usb && in_cut) {
    if (power_woke_from() == Sleep::power_cut) add_power(false, cut_start_ns);  // lost with the outbox
    add_power(true, wall_ns_at(changed_ms));
    in_cut = false;
    saving = false;
    Serial.println("power: back");
  }

  if (in_cut && !saving && battery_low()) {
    saving = true;
    saving_since = millis();
    Serial.println("power: battery low, telling N2 to sleep");
  }
  if (saving && millis() - saving_since >= TELL_N2_MS) {
    digitalWrite(LED_PIN, LOW);
    power_sleep(Sleep::power_cut, POWER_CUT_CHECK_S);
  }
}

// N1's links to the server, so that an outage can be told apart afterwards:
// Wi-Fi down (`wifi=false`), or Wi-Fi up without the broker (`mqtt=false`:
// the internet or the server), beside a power cut (`power`). Changes wait in
// RAM until both links are up and the clock is set, so a long outage, which
// can fill the outbox, still keeps its start:
//   link,node=n1,area=room1 wifi=true,mqtt=false 1797370200000000000
struct LinkChange {
  uint32_t at_ms;
  bool wifi;
  bool mqtt;
};
constexpr int LINK_CHANGES_MAX = 16;

static void watch_links() {
  static bool wifi = false, mqtt = false;  // neither at boot
  static LinkChange changes[LINK_CHANGES_MAX];
  static int count = 0;
  const bool now_wifi = WiFi.isConnected();
  const bool now_mqtt = uplink_connected();
  if (now_wifi != wifi || now_mqtt != mqtt) {
    wifi = now_wifi;
    mqtt = now_mqtt;
    // A long outage that flaps fills the list: the newest change then
    // replaces the last one, and the outage's start stays.
    changes[count < LINK_CHANGES_MAX ? count++ : LINK_CHANGES_MAX - 1] = {millis(), wifi, mqtt};
  }
  if (count == 0 || !wifi || !mqtt || wall_ns_at(millis()) == 0) return;
  const Node &n1 = node_of(Role::n1);
  for (int i = 0; i < count; i++) {
    char line[96];
    snprintf(line, sizeof line, "link,node=%s,area=%s wifi=%s,mqtt=%s %lld\n", n1.name, n1.area,
             changes[i].wifi ? "true" : "false", changes[i].mqtt ? "true" : "false",
             static_cast<long long>(wall_ns_at(changes[i].at_ms)));
    outbox_add_lines(n1, line);
    Serial.print(line);
  }
  count = 0;
}

// Without its outbox N1 sends nothing, so such a version never confirms and
// rolls back.
static void confirm_when_working() {
  static bool checked = false;
  static uint32_t last_check = 0;
  if (!outbox_ready || !ota_unconfirmed() || !uplink_connected()) return;
  if (checked && millis() - last_check < REACHABILITY_RETRY_MS) return;
  checked = true;
  last_check = millis();
  if (ota_server_reachable()) {
    ota_confirm();
  } else {
    Serial.println("ota: update server not reachable yet");
  }
}

// The network has several access points, and N1 stays on the one it joined,
// however weak it becomes; a weak one cannot carry the uplink. The signal is
// read once a minute, and when the last five readings average weak, N1 scans
// for the network. Only an access point at least 8 dB stronger is worth the
// reconnect, which rejoins the strongest one by itself (all-channel scan,
// sorted by signal). A scan takes N1 off its channel, and N2's reports sent
// meanwhile are lost: the average keeps a single dip from starting one, and
// after a scan five new readings are needed.
static void roam() {
  static uint32_t last_check = 0;
  static int readings[RSSI_WINDOW];
  static int count = 0;  // readings since the last scan or disconnect
  const int16_t found = WiFi.scanComplete();
  if (found >= 0) {
    int best = -127;
    for (int i = 0; i < found; i++) best = max(best, static_cast<int>(WiFi.RSSI(static_cast<uint8_t>(i))));
    WiFi.scanDelete();
    if (WiFi.isConnected() && best >= WiFi.RSSI() + BETTER_BY_DB) WiFi.reconnect();
    return;
  }
  if (found == WIFI_SCAN_RUNNING || millis() - last_check < RSSI_CHECK_MS) return;
  last_check = millis();
  if (!WiFi.isConnected()) {
    count = 0;
    return;
  }
  readings[count % RSSI_WINDOW] = WiFi.RSSI();
  if (++count < RSSI_WINDOW) return;
  int sum = 0;
  for (int reading : readings) sum += reading;
  if (sum >= WEAK_MEAN_RSSI * RSSI_WINDOW) return;
  count = 0;
  WiFi.scanNetworks(true, false, false, SCAN_MS_PER_CHANNEL, 0, keys->wifi_ssid);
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
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  outbox_ready = outbox_begin();
  if (!outbox_ready) Serial.println("outbox: not enough PSRAM");
  if (!audio_begin(true)) Serial.println("audio: I2S setup failed");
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

  watch_links();

  Message message;
  while (uplink_receive(message)) on_message(message);
  Packet packet;
  while (link_receive(packet)) on_packet(packet);
  Frame frame;
  while (audio_next(frame)) take_frame(frame);

  static uint32_t last_tick = 0;
  if (millis() - last_tick >= TICK_MS) {
    last_tick = millis();
    detect_tick(last_tick);
    EventRecord event;
    while (detect_next_event(event)) add_event(event);
    digitalWrite(LED_PIN, detect_led(Role::n1, last_tick) ? HIGH : LOW);
  }
  if (config_line_due) add_config_line();
  watch_power();

  static uint32_t last_status = 0;
  if (millis() - last_status >= STATUS_MS) {
    last_status = millis();
    add_status();
    add_radio_profile();
  }
  outbox_service();
  roam();

  confirm_when_working();
  if (uplink_connected() && ota_wanted(latest)) ota_install(latest);
}
