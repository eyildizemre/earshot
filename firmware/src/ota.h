// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

// Updates over HTTPS from the update server, and the rollback guard.
//
// A new version boots unconfirmed. It confirms itself once it has shown that
// it works: N1 when MQTT is up and the update server answers, N2 and N3 when
// N1 answers them. Unconfirmed after a few minutes, or reset before that, the
// node returns to the previous version, which then never installs the failed
// version again: a fixed release needs a new version number. A timer of its
// own enforces the deadline, so a version whose loop hangs rolls back too.

#pragma once

#include <stdint.h>

struct Release {
  char version[16];  // empty: none
  uint8_t sha256[32];
};

// At boot, before anything else: settles how the last update ended, and
// starts the deadline of an unconfirmed version.
void ota_begin();

bool ota_unconfirmed();
void ota_confirm();

// The last version that did not confirm on this node, or "".
const char *ota_failed();

// Reads the server's announcement: {"version": "...", "sha256": "<64 hex digits>"}.
bool ota_parse(const char *json, Release &out);

// Whether to install this release now.
bool ota_wanted(const Release &release);

// Downloads, checks and installs the release, then restarts into it. Needs
// Wi-Fi; returns only on failure, and then waits a while before the next try.
void ota_install(const Release &release);

// Whether the update server serves this node's own version: a small request,
// no download.
bool ota_server_reachable();
