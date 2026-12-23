// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// The ESP-NOW link between N1 and the other two nodes: encrypted unicast,
// keys from NVS. N2 and N3 send reports; N1 answers each packet.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "audio.h"
#include "node.h"
#include "provisioning.h"

constexpr uint8_t REPORT_FORMAT = 4;
constexpr uint8_t OLDEST_REPORT_FORMAT = 3;  // the oldest with the same fields before `door`
constexpr uint8_t DOOR_NONE = 0xff;  // a report from a node without a door

// N2 or N3 to N1: N2 once a second with the frames since its last report,
// N3 when it wakes. N1 stamps each on arrival; age_ms places the frames in
// time. Formats from OLDEST_REPORT_FORMAT on share the fields before `door`,
// so N1 reads the status of a node on another format; `door` comes before
// the frames so that its place does not depend on FRAME_RATE.
struct __attribute__((packed)) Report {
  uint8_t format;  // REPORT_FORMAT
  uint8_t bands;   // the sender's BAND_COUNT
  uint8_t frames;  // frames carried; 0 in a channel probe
  uint32_t seq;    // the first frame's counter
  uint16_t age_ms;  // from the end of the last frame to sending
  uint32_t uptime_s;
  uint16_t battery_mv;
  uint8_t usb;
  uint8_t reset;  // esp_reset_reason_t
  char fw[16];
  char ota_failed[16];
  uint8_t door;        // N3: 1 open, 0 closed; others DOOR_NONE
  uint8_t door_event;  // 1: an edge or a heartbeat, for a door line
  int16_t level[FRAME_RATE][BAND_COUNT];
  uint8_t cut_ms[FRAME_RATE];  // Frame::cut_ms
};
static_assert(sizeof(Report) <= 250, "an ESP-NOW packet carries at most 250 bytes");

// N1's answer to every packet from N2 or N3, whatever its format, so a node
// on an older version still learns of an update. Fields are only ever
// appended, never moved: an older node reads the part it knows.
struct __attribute__((packed)) Answer {
  char ota_version[16];  // empty: nothing to install
  uint8_t ota_sha256[32];
  uint8_t led;  // 1: the receiver's LED is lit
  uint16_t sleep_s;  // N2: sleep this long, then ask again (N1 waits out a power cut)
};

struct Packet {
  Role from;
  int rssi;
  uint32_t at_ms;  // millis() on arrival
  size_t len;
  uint8_t data[250];
};

bool link_begin(const Secrets &secrets);
bool link_add_peer(Role peer, const Secrets &secrets);

// Sends and waits for the peer's radio to acknowledge; false without one.
bool link_send(Role to, const void *data, size_t len);

// The next packet from a known node, if one arrived.
bool link_receive(Packet &out);
