# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""Per-band offsets between N2's and N1's microphones, from two layouts.

Reads record.py's takes. Both boxes hear the same pink noise side by side,
once in layout a and once with their places swapped (layout b). In each
layout N2 - N1 is the mics' difference plus whatever the two places differ
by; swapping flips the sign of the place, so the mean of the two layouts
leaves the mics' difference. Half their difference is the place's share,
printed as a check.

The bands are the firmware's: the band count comes from
firmware/src/bands.h and the filters from firmware/tools/bands.py, run
forward as the nodes run them.

The result is written as calibration lines, one per node, each field the
correction to add to that node's raw dBFS to put it on N1's scale (N1's are
0). The script prints the command that writes them on the VPS.

Usage: uv run --no-project --with numpy --with scipy python -I offsets.py [layout_a] [layout_b]
"""

import re
import sys
import time
import wave
from pathlib import Path

import numpy as np
from scipy.signal import butter, sosfilt

HERE = Path(__file__).resolve().parent
FIRMWARE = HERE.parents[1] / "firmware"
sys.path.insert(0, str(FIRMWARE / "tools"))
sys.dont_write_bytecode = True  # leave no __pycache__ in the firmware folder
import bands  # noqa: E402  (the firmware's band layout)

SKIP_S = 0.3  # the filters settle at the start of each take
NODES = {"n1": "room1", "n2": "kitchen"}


def band_filters():
    header = (FIRMWARE / "src" / "bands.h").read_text()
    count = int(re.search(r"BAND_COUNT = (\d+);", header).group(1))
    edges = np.geomspace(bands.LOW, bands.HIGH, count + 1)
    names = [bands.name(c) for c in np.sqrt(edges[:-1] * edges[1:])]
    sos = [butter(4, [lo, hi], btype="bandpass", fs=bands.RATE, output="sos") for lo, hi in zip(edges[:-1], edges[1:])]
    return names, sos


def read(path):
    with wave.open(str(path)) as w:
        if w.getframerate() != bands.RATE:
            sys.exit(f"{path}: {w.getframerate()} Hz, expected {bands.RATE}")
        return np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(float) / 32768


def levels(layout, node, sos):
    """Per take and band: the mean energy, in dBFS."""
    files = sorted((HERE / "takes" / layout).glob(f"{node}-*.wav"))
    if not files:
        sys.exit(f"no takes for {node} in takes/{layout}")
    skip = int(SKIP_S * bands.RATE)
    out = []
    for f in files:
        x = read(f)
        out.append([10 * np.log10(np.mean(sosfilt(s, x)[skip:] ** 2) + 1e-20) for s in sos])
    return np.array(out)  # takes x bands


def mean_db(per_take):
    return 10 * np.log10(np.mean(10 ** (per_take / 10), axis=0))


def main():
    layout_a = sys.argv[1] if len(sys.argv) > 1 else "a"
    layout_b = sys.argv[2] if len(sys.argv) > 2 else "b"
    names, sos = band_filters()
    diff = {}
    for layout in (layout_a, layout_b):
        n1 = levels(layout, "n1", sos)
        n2 = levels(layout, "n2", sos)
        diff[layout] = mean_db(n2) - mean_db(n1)
        spread = np.std(n2 - n1, axis=0)
        print(f"layout {layout}: {len(n1)} takes")
        for b, name in enumerate(names):
            print(f"  {name:>6}  n1 {mean_db(n1)[b]:7.1f}  n2 {mean_db(n2)[b]:7.1f}  "
                  f"n2-n1 {diff[layout][b]:+5.1f}  (spread over takes {spread[b]:.1f})")

    mics = (diff[layout_a] + diff[layout_b]) / 2
    place = (diff[layout_a] - diff[layout_b]) / 2
    print("\nband    mics (n2-n1)  place")
    for b, name in enumerate(names):
        print(f"{name:>6}  {mics[b]:+6.1f}        {place[b]:+5.1f}")

    now_ns = time.time_ns()
    lines = []
    for node, area in NODES.items():
        corr = np.zeros(len(names)) if node == "n1" else -mics
        fields = ",".join(f"{name}={c + 0.0:.1f}" for name, c in zip(names, corr))
        lines.append(f"calibration,node={node},area={area} {fields} {now_ns}")
    print("\nOn the VPS, in ~/earshot:\n")
    print("sudo docker compose exec -T influxdb influx write --bucket earshot --org earshot <<'EOF'")
    print("\n".join(lines))
    print("EOF")


if __name__ == "__main__":
    main()
