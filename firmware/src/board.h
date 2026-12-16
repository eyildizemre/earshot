// What a node reports about itself in its status line.

#pragma once

#include <stdint.h>

// The battery's voltage, from the divider on D0 that halves it.
uint16_t battery_mv();

// Whether USB powers the board: the divider on D1 reads about 2.5 V then,
// 0 V on battery. N1 and N2 only: on N3, D1 is the door's reed.
bool on_usb();

// The cause of the last reset, as the status line names it.
const char *reset_name(uint8_t reason);
