# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""Record raw audio from N1 and N2 at the same time, both running mic-test.

Unlike bench/mic-test/record.py, nothing is filtered or scaled: the samples
are the top 16 of the INMP441's 24 bits, as the boards send them, so the two
boards' levels stay comparable. mic-test sends 5 s per request; a take is
one request, and several takes make a layout.

The ports are opened without touching DTR or RTS, which would reset the
boards.

Usage: python record.py <N1's port> <N2's port> <layout> [takes]
  writes takes/<layout>/n1-01.wav, n2-01.wav, ... (6 takes by default)
Run it with PlatformIO's Python, which has pyserial. /dev/serial/by-id/ names
each port by its board's MAC address, so the two cannot be mixed up.
"""

import sys
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import serial

RATE = 16000
SECONDS = 5  # mic-test's RECORD_SECONDS
NBYTES = RATE * SECONDS * 2


def take(link):
    link.reset_input_buffer()
    link.write(b"r")
    if not link.read_until(b"REC\n").endswith(b"REC\n"):
        sys.exit(f"{link.port}: no answer: is mic-test running?")
    data = link.read(NBYTES)
    if len(data) != NBYTES:
        sys.exit(f"{link.port}: got {len(data)} of {NBYTES} bytes")
    return data


def main():
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    ports = {"n1": sys.argv[1], "n2": sys.argv[2]}
    layout = sys.argv[3]
    takes = int(sys.argv[4]) if len(sys.argv) == 5 else 6
    folder = Path(__file__).with_name("takes") / layout
    folder.mkdir(parents=True, exist_ok=True)
    links = {node: serial.Serial(port, 115200, timeout=SECONDS + 5) for node, port in ports.items()}

    for i in range(1, takes + 1):
        with ThreadPoolExecutor() as pool:  # both boards at once
            recordings = list(pool.map(take, links.values()))
        for node, data in zip(links, recordings):
            with wave.open(str(folder / f"{node}-{i:02d}.wav"), "wb") as w:
                w.setnchannels(1)
                w.setsampwidth(2)
                w.setframerate(RATE)
                w.writeframes(data)
        print(f"take {i}/{takes} done")
    print(f"saved in {folder}")


if __name__ == "__main__":
    main()
