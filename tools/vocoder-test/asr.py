# SPDX-FileCopyrightText: 2026 Emre Yıldız
# SPDX-License-Identifier: GPL-3.0-only

"""The machine check of the vocoder test: a speech recogniser in the
attacker's place. Whisper (small, through faster-whisper) transcribes the
files vocode.py wrote.

Read the clean files' lines first: if the recogniser cannot transcribe the
clean takes, its silence on the vocoded ones says nothing.

The model (about 460 MB) is downloaded on the first run.

Usage: uv run --no-project --python 3.13 --with faster-whisper python -I asr.py <vocode.py's output folder> <language, e.g. tr> [glob]
  glob: which files to transcribe, default */*.wav (e.g. */*_clean.wav)
"""

import sys
import wave
from pathlib import Path

import numpy as np
from faster_whisper import WhisperModel

RATE = 16000  # what Whisper expects


# Reading the files here keeps PyAV out of the way: some of its versions
# break faster-whisper's own decoder.
def read(path):
    with wave.open(str(path)) as w:
        if w.getframerate() != RATE or w.getnchannels() != 1:
            sys.exit(f"{path}: expected {RATE} Hz mono")
        x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16)
    return x.astype(np.float32) / 32768


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    out, language = Path(sys.argv[1]), sys.argv[2]
    pattern = sys.argv[3] if len(sys.argv) == 4 else "*/*.wav"
    model = WhisperModel("small", device="cpu", compute_type="int8")
    for path in sorted(out.glob(pattern)):
        # Temperature 0: by default Whisper retries a poor result with random
        # guesses. What it makes of noise can still differ between runs.
        segments, _ = model.transcribe(read(path), language=language, beam_size=5, temperature=0)
        text = " ".join(s.text.strip() for s in segments)
        print(f"{path.relative_to(out)}: {text or '-'}", flush=True)


if __name__ == "__main__":
    main()
