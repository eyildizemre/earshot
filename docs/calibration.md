# Calibration

Earshot compares the levels of two microphones, so the two must read the same sound the
same way. They do not by themselves: each microphone sits in its own box, behind its own
hole, and no two parts are identical. This measurement gives the difference per band,
which is what N2's levels need to be on N1's scale ([decisions](decisions.md) D8, D20).

In short: the two nodes agree within 1 dB in the three bands at 125 Hz, 250 Hz, and 1 kHz.
At 500 Hz, 2 kHz, and 4 kHz they differ by 1.6 to 4.3 dB.

## Method

Both boxes, closed as they are when mounted, stood side by side about 25 cm in front of a
laptop playing pink noise, which has equal energy in every octave. Both recorded it at the
same time, in six takes of 5 seconds.

Two places are never equally loud, even side by side. So the boxes then swapped places and
the takes were repeated. In each layout, N2 minus N1 is the difference between the
microphones plus the difference between the places, and swapping turns the sign of the
second. The mean of the two layouts leaves the microphones; half their difference is the
places.

The noise was at about -30 dBFS at the microphones, 40 dB above the quiet room. The levels
were computed with the nodes' own filters.

## Results

| band | N2 minus N1 | places | correction added to N2 |
|---|---|---|---|
| 125 Hz | +0.1 dB | -0.3 dB | -0.1 dB |
| 250 Hz | +0.8 dB | +0.1 dB | -0.8 dB |
| 500 Hz | -4.3 dB | +0.4 dB | **+4.3 dB** |
| 1 kHz | +0.1 dB | -1.5 dB | -0.1 dB |
| 2 kHz | +1.6 dB | -2.1 dB | -1.6 dB |
| 4 kHz | +2.0 dB | +1.1 dB | -2.0 dB |

N1 is the reference, so its corrections are 0.

**How well it repeats.** Each layout was measured twice. The laptop was nudged by about
2 cm after the first measurement, so the result comes from the two layouts recorded with it
untouched. Lifting a box and putting it back changed no band by more than 0.2 dB. Using
the first measurement instead moves the result by up to 0.5 dB, at 4 kHz.

**The difference at 500 Hz** was the same in every layout, so it belongs to the boxes and
not to the places. Which part of a box causes it was not measured.

## How the corrections are used

They are stored in InfluxDB beside the data, one line per node, and added in the query
wherever the two nodes are compared. The stored levels stay as measured, so a better
calibration would correct past data too.

The detection on N1 uses the levels uncorrected. A constant shift does not change a
correlation; it only enters the comparison of which side is louder, which asks for at least
12 dB.

The corrections hold for the boxes as they were measured. Opening a box or tightening its
lid can change them.

## Absolute levels

The nodes' levels are relative to the microphone's full scale (dBFS), not to the quietest
audible sound (dB SPL). For a rough conversion, two devices with a sound-meter app measured
the same noise where N1 stood:

| device | reading | N1 in the same place | dB SPL is about |
|---|---|---|---|
| phone | 66 dB SPL | -30 dBFS | dBFS + 96 |
| tablet | 72 dB SPL | -30 dBFS | dBFS + 102 |

That gives **dB SPL ≈ dBFS + 99, give or take 3 dB**. It holds only for the sum of the six
bands, not for one band, and only for broadband sound like this noise.

It is approximate for a reason that is still open. The microphone's datasheet (-26 dBFS at
94 dB SPL) would give dBFS + 120, about 20 dB more than either device. Neither device is a
reference, and the box may amplify some bands. Nothing in the detection depends on the
absolute level.

## Repeating it

With both boards running `bench/mic-test/` and [uv](https://docs.astral.sh/uv/) installed,
from the repository's root:

```sh
uv run --no-project --with numpy python -I tools/calibration/pink.py    # writes pink.wav

# Play pink.wav. With PlatformIO's Python, and the ports from /dev/serial/by-id/:
python tools/calibration/record.py <N1's port> <N2's port> a
# Swap the two boxes, leave the speaker where it is:
python tools/calibration/record.py <N1's port> <N2's port> b

uv run --no-project --with numpy --with scipy python -I tools/calibration/offsets.py a b
```

`offsets.py` prints the tables above and the command that stores the corrections. The nodes
need their own firmware again afterwards (`firmware/`); their secrets stay in the flash.
