# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""Noise-vocode the mic takes at candidate band counts and frame rates.

Each version keeps only what a node would send: one level per band per
frame. The levels are rebuilt the way an attacker would try it: linear
interpolation between frame centres, band-limited noise modulated by them
(Shannon et al., Science, 1995). If speech cannot be followed here, it cannot
be followed from the stored data either.

Bands are log-spaced over 88-5657 Hz, the outer edges of the octave bands
centred on 125 Hz and 4 kHz; 6 bands are exactly those octaves.

Every take gets a folder of numbered files, to be played in number order:
the most reduced first, a positive control (4 bands at 100 frames/s, close
to Shannon's condition, which should be largely intelligible) and the clean
take last, so the clean version cannot prime the listening.

The takes are 16 kHz mono WAV files named take*.wav, as
bench/mic-test/record.py saves them.

Usage: uv run --no-project --with numpy --with scipy python -I vocode.py <takes folder> <output folder>
"""

import sys
import wave
from pathlib import Path

import numpy as np
from scipy.signal import butter, sosfiltfilt

RATE = 16000
LOW, HIGH = 125 / 2**0.5, 4000 * 2**0.5
BANDS = (4, 6, 8, 12)
FRAME_RATES = (5, 10, 20)
CONTROL = (4, 100)


def read(path):
    with wave.open(str(path)) as w:
        if w.getframerate() != RATE or w.getnchannels() != 1:
            sys.exit(f"{path}: expected {RATE} Hz mono")
        x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16)
    return x.astype(float) / 32768


def write(path, x):
    x = 0.7 * x / (np.max(np.abs(x)) or 1)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((x * 32767).astype(np.int16).tobytes())


def vocode(x, bands, fps, rng):
    edges = np.geomspace(LOW, HIGH, bands + 1)
    hop = RATE // fps
    n = len(x) // hop * hop
    x = x[:n]
    centres = (np.arange(n // hop) + 0.5) * hop
    out = np.zeros(n)
    for lo, hi in zip(edges[:-1], edges[1:]):
        sos = butter(4, [lo, hi], btype="bandpass", fs=RATE, output="sos")
        level = np.sqrt((sosfiltfilt(sos, x) ** 2).reshape(-1, hop).mean(1))
        envelope = np.interp(np.arange(n), centres, level)
        noise = sosfiltfilt(sos, rng.standard_normal(n))
        out += envelope * noise / np.sqrt(np.mean(noise**2))
    return out


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    takes, out = Path(sys.argv[1]), Path(sys.argv[2])
    rng = np.random.default_rng(0)
    # Fewest frames per second first, then fewest bands: most reduced first.
    versions = [(b, f) for f in FRAME_RATES for b in BANDS] + [CONTROL]
    for take in sorted(takes.glob("take*.wav")):
        x = read(take)
        folder = out / take.stem
        folder.mkdir(parents=True, exist_ok=True)
        for i, (b, f) in enumerate(versions, 1):
            write(folder / f"{i:02d}_{b}bands_{f}fps.wav", vocode(x, b, f, rng))
        write(folder / f"{len(versions) + 1:02d}_clean.wav", x)
        print(f"{take.name}: {len(versions) + 1} files in {folder}")


if __name__ == "__main__":
    main()
