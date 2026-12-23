# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""Write pink.wav: pink noise for the side-by-side calibration.

Pink noise has equal energy per octave, so every band gets a similar level.
Content below 60 Hz is removed: small speakers cannot play it anyway.

Usage: uv run --no-project --with numpy python -I pink.py [seconds]
"""

import sys
import wave
from pathlib import Path

import numpy as np

RATE = 48000


def pink(seconds):
    n = int(RATE * seconds)
    spectrum = np.fft.rfft(np.random.default_rng(7).standard_normal(n))
    f = np.fft.rfftfreq(n, 1 / RATE)
    spectrum[1:] /= np.sqrt(f[1:])  # 1/f power
    spectrum[f < 60] = 0
    x = np.fft.irfft(spectrum, n)
    x *= 10 ** (-12 / 20) / np.sqrt(np.mean(x**2))  # -12 dBFS rms
    fade = int(0.5 * RATE)
    x[:fade] *= np.linspace(0, 1, fade)
    x[-fade:] *= np.linspace(1, 0, fade)
    return np.clip(x, -1, 1)


def main():
    seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 120
    out = Path(__file__).with_name("pink.wav")
    with wave.open(str(out), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((pink(seconds) * 32767).astype(np.int16).tobytes())
    print(f"wrote {out}: {seconds:.0f} s")


if __name__ == "__main__":
    main()
