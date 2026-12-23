# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""Save a short recording from the mic-test firmware as a WAV file.

Opening the port resets the board, so the recording starts once it has
booted (a few seconds). The audio is high-passed and scaled up for
listening; the gain is printed, since the raw level is quiet by design
(the INMP441 keeps headroom up to 120 dB SPL).

Usage: python record.py [port] [output.wav]
"""

import array
import math
import sys
import wave

import serial

RATE = 16000
SECONDS = 5  # must match RECORD_SECONDS in src/main.cpp
NBYTES = RATE * SECONDS * 2

port = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
out = sys.argv[2] if len(sys.argv) > 2 else "recording.wav"

link = serial.Serial()
link.port = port
link.baudrate = 115200
link.timeout = SECONDS + 10  # boot time plus the recording
# Keep DTR and RTS low: on the ESP32-S3's USB serial some combinations reset the chip.
link.dtr = False
link.rts = False
link.open()
link.reset_input_buffer()
link.write(b"r")
print("waiting for the board...")
if not link.read_until(b"REC\n").endswith(b"REC\n"):
    sys.exit("no answer from the board: is mic-test running?")
print(f"recording {SECONDS} s: speak now")
data = link.read(NBYTES)
link.close()
if len(data) != NBYTES:
    sys.exit(f"got {len(data)} of {NBYTES} bytes")

# One-pole high-pass at ~20 Hz: removes the slow drift the microphone shows
# for a few seconds after power-up, leaves speech untouched.
alpha = 1 / (1 + 2 * math.pi * 20 / RATE)
raw = array.array("h", data)
filtered = []
y = 0.0
prev = raw[0]
for x in raw:
    y = alpha * (y + x - prev)
    prev = x
    filtered.append(y)
peak = max(abs(v) for v in filtered) or 1
gain = 0.7 * 32767 / peak
samples = array.array("h", (round(v * gain) for v in filtered))
print(f"gain x{gain:.1f} ({20 * math.log10(gain):+.0f} dB)")

with wave.open(out, "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes(samples.tobytes())
print(f"saved {out}")
