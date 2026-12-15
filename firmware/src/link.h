// The ESP-NOW link between N1 and the other two nodes: encrypted unicast,
// keys from NVS. N2 and N3 send reports; N1 answers each packet.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "node.h"
#include "provisioning.h"

constexpr uint8_t REPORT_FORMAT = 1;

// N2 or N3 to N1.
struct __attribute__((packed)) Report {
  uint8_t format;  // REPORT_FORMAT
  uint32_t seq;    // counts every report since boot
  char fw[16];
};

// N1's answer to every packet from N2 or N3, whatever its format, so a node
// on an older version still learns of an update. Fields are only ever
// appended, never moved: an older node reads the part it knows.
struct __attribute__((packed)) Answer {
  char ota_version[16];  // empty: nothing to install
  uint8_t ota_sha256[32];
  uint8_t led;  // 1: the receiver's LED is lit
};

struct Packet {
  Role from;
  int rssi;
  size_t len;
  uint8_t data[250];
};

bool link_begin(const Secrets &secrets);
bool link_add_peer(Role peer, const Secrets &secrets);

// Sends and waits for the peer's radio to acknowledge; false without one.
bool link_send(Role to, const void *data, size_t len);

// The next packet from a known node, if one arrived.
bool link_receive(Packet &out);
