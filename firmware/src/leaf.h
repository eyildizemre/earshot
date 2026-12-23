// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// What N2 and N3 share: the ESP-NOW link to N1, and what N1's answers carry
// (this version's confirmation, the LED verdict, an update to install).

#pragma once

#include <stdint.h>

#include "link.h"
#include "node.h"
#include "provisioning.h"

// Starts the radio with N1 as the only peer; leaf_search_channel() then
// finds N1's channel. N2 has the LED and sleeps when N1 says so.
void leaf_begin(const Node &self, const Secrets &secrets);

// Fills in the status fields and sends; after a few unacknowledged reports
// in a row it searches for N1's channel again.
bool leaf_send(Report &report);

// Tries the channels the network is heard on, then all; true once N1
// answered.
bool leaf_search_channel();

uint8_t leaf_channel();
void leaf_set_channel(uint8_t channel);

// Reads N1's answers. Returns whether one arrived. Installing an announced
// update, or N2's sleep, does not return.
bool leaf_take_answers();

// When N1 last answered, in millis().
uint32_t leaf_last_answer_ms();
