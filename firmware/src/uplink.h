// N1's connection to the server: MQTT over WebSocket and TLS, through the
// Cloudflare tunnel. The client reconnects on its own after a drop.

#pragma once

#include "provisioning.h"

struct Message {
  char topic[24];
  char payload[512];
};

void uplink_begin(const Secrets &secrets);
bool uplink_connected();

// The next message on a subscribed topic, if one arrived; none before
// uplink_begin().
bool uplink_receive(Message &out);
