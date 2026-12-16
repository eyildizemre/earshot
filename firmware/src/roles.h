// What each role does. N1 is on Wi-Fi and MQTT and is the hub of the
// ESP-NOW link; N2 and N3 reach the server only through it.

#pragma once

#include "node.h"
#include "provisioning.h"

void n1_setup(const Secrets &secrets);
void n1_loop();

void leaf_setup(const Node &self, const Secrets &secrets);
void leaf_loop();
