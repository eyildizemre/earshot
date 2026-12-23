// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// What each role does. N1 is on Wi-Fi and MQTT and is the hub of the
// ESP-NOW link; N2 (the kitchen's microphone) and N3 (the door) reach the
// server only through it.

#pragma once

#include "node.h"
#include "provisioning.h"

void n1_setup(const Secrets &secrets);
void n1_loop();

void n2_setup(const Node &self, const Secrets &secrets);
void n2_loop();

void n3_setup(const Node &self, const Secrets &secrets);
void n3_loop();
