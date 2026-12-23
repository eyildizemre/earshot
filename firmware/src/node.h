// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// Which node this board is. One image runs on all three boards; the MAC
// address decides the role and the area.

#pragma once

#include <stdint.h>

enum class Role : uint8_t { n1, n2, n3 };

struct Node {
  Role role;
  const char *name;  // the node tag and topic: earshot/<name>
  const char *area;  // the area tag: where the box hangs
  uint8_t mac[6];
};

// The entry for this board, or nullptr when its MAC is not in the table.
const Node *find_self();

const Node &node_of(Role role);
