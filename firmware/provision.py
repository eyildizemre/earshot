# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""Write a node's secrets into its NVS over USB serial.

The firmware image holds no secret. This script reads them from
secrets.conf next to it (never committed; one key=value per line, # starts
a comment), asks the board which node it is, and sends only what that node
needs: N1 gets the MQTT password, N2 and N3 never do. Then it prints which
secrets the board holds, never their values, and restarts the board.

secrets.conf:
    wifi_ssid=<network name>
    mqtt_password=<n1's MQTT password>
    espnow_pmk=<32 hex digits>
    espnow_lmk=<32 hex digits>

Usage: python provision.py <port>
Run it with PlatformIO's Python, which has pyserial. The port must be free:
close any serial monitor first.
"""

import sys
import time
from pathlib import Path

import serial

SECRETS = Path(__file__).with_name("secrets.conf")
FOR_EVERY_NODE = ("wifi_ssid", "espnow_pmk", "espnow_lmk")
FOR_N1_ONLY = ("mqtt_password",)
BOOT_TIMEOUT_S = 15  # opening the port resets the board


def read_secrets(path):
    secrets = {}
    for number, raw in enumerate(path.read_text().splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        key, sep, value = line.partition("=")
        if not sep:
            sys.exit(f"{path.name} line {number}: expected key=value")
        secrets[key.strip()] = value.strip()
    return secrets


def answer(link, timeout_s):
    """The next line from the board that starts with 'prov ', or None."""
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        line = link.readline().decode(errors="replace").strip()
        if line.startswith("prov "):
            return line[len("prov "):]
    return None


def command(link, line, timeout_s=5):
    link.write(line.encode() + b"\n")
    return answer(link, timeout_s)


def board_info(link):
    """Asks until the board has booted and answers; returns its info fields."""
    deadline = time.monotonic() + BOOT_TIMEOUT_S
    while time.monotonic() < deadline:
        reply = command(link, "info", timeout_s=1)
        if reply and reply.startswith("info "):
            return dict(field.split("=", 1) for field in reply.split()[1:])
    sys.exit("no answer from the board: is the earshot firmware on it?")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if not SECRETS.exists():
        sys.exit(f"{SECRETS} is missing")
    secrets = read_secrets(SECRETS)

    link = serial.Serial()
    link.port = sys.argv[1]
    link.baudrate = 115200
    link.timeout = 0.2
    # Keep DTR and RTS low: on the ESP32-S3's USB serial some combinations
    # hold the chip in reset or put it into download mode.
    link.dtr = False
    link.rts = False
    link.open()

    info = board_info(link)
    node = info["node"]
    print(f"board {info['mac']} is {node} ({info['area']})")

    keys = FOR_EVERY_NODE + (FOR_N1_ONLY if node == "n1" else ())
    absent = [key for key in keys if not secrets.get(key)]
    if absent:
        sys.exit(f"{SECRETS.name} has no value for: {', '.join(absent)}")

    for key in keys:
        reply = command(link, f"set {key} {secrets[key]}")
        if reply != f"ok {key}":
            sys.exit(f"{key}: {reply or 'no answer'}")
        print(f"{key}: stored")

    print(f"the board holds: {board_info(link)['have']}")
    command(link, "restart")
    link.close()
    print("restarted")


if __name__ == "__main__":
    main()
