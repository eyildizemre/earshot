#include "outbox.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <stdlib.h>
#include <string.h>

#include "uplink.h"

constexpr size_t TEXT_MAX = 640;  // an event line with 8 bands fits
constexpr size_t SLOTS = 6400;    // ~4 MB: 2 messages a second for about 50 minutes
constexpr uint32_t ACK_TIMEOUT_MS = 10000;

struct Slot {
  uint32_t id;  // counts every message added, so a slot is known after the ring moves
  const Node *node;
  bool is_bands;
  union {
    BandsBlock bands;
    char text[TEXT_MAX];
  };
};

static Slot *ring = nullptr;
static size_t head = 0;  // the oldest message
static size_t count = 0;
static uint32_t next_id = 0;

bool outbox_begin() {
  ring = static_cast<Slot *>(heap_caps_malloc(SLOTS * sizeof(Slot), MALLOC_CAP_SPIRAM));
  return ring != nullptr;
}

static Slot *push(const Node &node, bool is_bands) {
  if (ring == nullptr) return nullptr;
  if (count == SLOTS) {  // full: the oldest gives way
    head = (head + 1) % SLOTS;
    count--;
  }
  Slot &slot = ring[(head + count) % SLOTS];
  count++;
  slot.id = next_id++;
  slot.node = &node;
  slot.is_bands = is_bands;
  return &slot;
}

size_t outbox_count() { return count; }

void outbox_add_bands(const Node &node, const BandsBlock &block) {
  Slot *slot = push(node, true);
  if (slot != nullptr) slot->bands = block;
}

void outbox_add_lines(const Node &node, const char *lines) {
  if (strlen(lines) >= TEXT_MAX) {
    Serial.printf("outbox: %u bytes for %s, too long, dropped\n", static_cast<unsigned>(strlen(lines)), node.name);
    return;
  }
  Slot *slot = push(node, false);
  if (slot != nullptr) strlcpy(slot->text, lines, TEXT_MAX);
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

void outbox_service() {
  static bool in_flight = false;
  static uint32_t flight_slot = 0;  // the id of the message in flight
  static int flight_msg = -1;       // its MQTT message id
  static uint32_t flight_connection = 0;
  static uint32_t sent_at = 0;
  static char payload[4096];

  if (count == 0 || !uplink_connected()) return;
  if (in_flight) {
    if (uplink_acked(flight_msg)) {
      in_flight = false;
      if (ring[head].id == flight_slot) {  // unless the ring already dropped it
        head = (head + 1) % SLOTS;
        count--;
      }
      if (count == 0) return;
    } else if (uplink_connection() == flight_connection && millis() - sent_at < ACK_TIMEOUT_MS) {
      return;
    }
    // Otherwise the connection changed or no ack came: send it again.
    // InfluxDB stores a point sent twice once.
  }

  const Slot &slot = ring[head];
  if (slot.is_bands) {
    format_bands(*slot.node, slot.bands, payload, sizeof payload);
  } else {
    strlcpy(payload, slot.text, sizeof payload);
  }
  char topic[16];
  snprintf(topic, sizeof topic, "earshot/%s", slot.node->name);
  flight_msg = uplink_publish(topic, payload);
  in_flight = flight_msg >= 0;
  flight_slot = slot.id;
  flight_connection = uplink_connection();
  sent_at = millis();
}
