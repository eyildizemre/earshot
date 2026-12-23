// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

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

// Counts connections: a message in flight on an older one needs sending again.
uint32_t uplink_connection();

// Publishes with QoS 1; returns the message id, or -1.
int uplink_publish(const char *topic, const char *payload);

// Whether the broker acknowledged the last message published.
bool uplink_acked(int id);

// The next message on a subscribed topic, if one arrived; none before
// uplink_begin().
bool uplink_receive(Message &out);
