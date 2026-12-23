// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

#include "outbox.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <stdlib.h>
#include <string.h>

#include "uplink.h"

constexpr size_t TEXT_MAX = 640;  // an event line with 8 bands fits
// About six hours of an outage: two bands messages a second (N1's and N2's)
// and a few text messages a minute (status, radio profile, events, doors).
// Bands take a slot of their own size, so the 640 bytes of a text slot go
// only to text: together about 5.7 MB of PSRAM.
constexpr size_t BANDS_SLOTS = 6 * 3600 * 2;
constexpr size_t TEXT_SLOTS = 6 * 60 * 8;
constexpr uint32_t ACK_TIMEOUT_MS = 10000;

struct Text {
  char lines[TEXT_MAX];
};

// Oldest first; when full, the oldest gives way.
template <typename T, size_t N>
struct Ring {
  struct Slot {
    uint32_t id;  // counts every message added, so a slot is known after the ring moves
    const Node *node;
    T item;
  };
  Slot *slots = nullptr;
  size_t head = 0;
  size_t count = 0;

  bool begin() {
    slots = static_cast<Slot *>(heap_caps_malloc(N * sizeof(Slot), MALLOC_CAP_SPIRAM));
    return slots != nullptr;
  }

  T *push(const Node &node, uint32_t id) {
    if (slots == nullptr) return nullptr;
    if (count == N) {
      head = (head + 1) % N;
      count--;
    }
    Slot &slot = slots[(head + count) % N];
    count++;
    slot.id = id;
    slot.node = &node;
    return &slot.item;
  }

  const Slot *oldest() const { return count > 0 ? &slots[head] : nullptr; }

  // Drops the oldest if it is the message `id`, unless the ring already did.
  void drop(uint32_t id) {
    if (count == 0 || slots[head].id != id) return;
    head = (head + 1) % N;
    count--;
  }
};

static Ring<BandsBlock, BANDS_SLOTS> bands;
static Ring<Text, TEXT_SLOTS> texts;
static uint32_t next_id = 0;

bool outbox_begin() { return texts.begin() && bands.begin(); }

size_t outbox_count() { return bands.count + texts.count; }

void outbox_add_bands(const Node &node, const BandsBlock &block) {
  BandsBlock *item = bands.push(node, next_id++);
  if (item != nullptr) *item = block;
}

void outbox_add_lines(const Node &node, const char *lines) {
  if (strlen(lines) >= TEXT_MAX) {
    Serial.printf("outbox: %u bytes for %s, too long, dropped\n", static_cast<unsigned>(strlen(lines)), node.name);
    return;
  }
  Text *item = texts.push(node, next_id++);
  if (item != nullptr) strlcpy(item->lines, lines, TEXT_MAX);
}

// One line per frame, with `cut` only on a frame the radio disturbed:
//   bands,node=n2,area=kitchen b125=-52.4,b250=-47.1,...,seq=48213i,cut=55i 1797370200000000000
static void format_bands(const Node &node, const BandsBlock &block, char *out, size_t size) {
  size_t n = 0;
  for (int f = 0; f < block.frames && n < size; f++) {
    n += snprintf(out + n, size - n, "bands,node=%s,area=%s ", node.name, node.area);
    for (int b = 0; b < BAND_COUNT && n < size; b++) {
      const int v = block.level[f][b];
      n += snprintf(out + n, size - n, "%s=%s%d.%d,", BAND_NAMES[b], v < 0 ? "-" : "", abs(v) / 10, abs(v) % 10);
    }
    const int64_t time_ns = block.first_ns + static_cast<int64_t>(f) * FRAME_MS * 1000000LL;
    if (n < size) n += snprintf(out + n, size - n, "seq=%lui", static_cast<unsigned long>(block.seq + f));
    if (n < size && block.cut_ms[f] > 0) n += snprintf(out + n, size - n, ",cut=%ui", block.cut_ms[f]);
    if (n < size) n += snprintf(out + n, size - n, " %lld\n", static_cast<long long>(time_ns));
  }
}

// Sends the oldest message of either ring once the last one is acknowledged.
void outbox_service() {
  static bool in_flight = false;
  static bool flight_is_bands = false;
  static uint32_t flight_id = 0;  // the id of the message in flight
  static int flight_msg = -1;     // its MQTT message id
  static uint32_t flight_connection = 0;
  static uint32_t sent_at = 0;
  static char payload[4096];

  if (outbox_count() == 0 || !uplink_connected()) return;
  if (in_flight) {
    if (uplink_acked(flight_msg)) {
      in_flight = false;
      if (flight_is_bands) {
        bands.drop(flight_id);
      } else {
        texts.drop(flight_id);
      }
      if (outbox_count() == 0) return;
    } else if (uplink_connection() == flight_connection && millis() - sent_at < ACK_TIMEOUT_MS) {
      return;
    }
    // Otherwise the connection changed or no ack came: send it again.
    // InfluxDB stores a point sent twice once.
  }

  const auto *b = bands.oldest();
  const auto *t = texts.oldest();
  flight_is_bands = b != nullptr && (t == nullptr || static_cast<int32_t>(b->id - t->id) < 0);
  const Node *node;
  if (flight_is_bands) {
    format_bands(*b->node, b->item, payload, sizeof payload);
    flight_id = b->id;
    node = b->node;
  } else {
    strlcpy(payload, t->item.lines, sizeof payload);
    flight_id = t->id;
    node = t->node;
  }
  char topic[16];
  snprintf(topic, sizeof topic, "earshot/%s", node->name);
  flight_msg = uplink_publish(topic, payload);
  in_flight = flight_msg >= 0;
  flight_connection = uplink_connection();
  sent_at = millis();
}
