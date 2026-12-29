# Earshot

A passive acoustic leakage sensor network, built for the CCE-802 IoT course
at SEEU (Fall 2026). Nodes in two neighbouring areas measure per-band sound
levels on the device; when one area's sound shows up at the other area's
node, the leak is logged and the red LED of the area whose sound got out
lights up. No audio leaves the devices.

## Why

Architectural acoustics measures speech privacy once, with test signals
(ASTM E2638 for closed rooms, E1130 for open offices). Earshot measures it
passively and continuously, in daily life, and tells the speaker at once.
Someone talks at their desk with the door closed, not shouting, and the LED
lights: their speech reaches the next room. The finding is the wall's poor
insulation; the practical message is "if you care about your privacy, lower
your voice". The LED speaks to the speaker first and to the neighbour
second. A sensor that listens for privacy must itself be harmless to
privacy, which is what the band and frame-rate choice below is about.

## How it works

![The Grafana dashboard: the leaks each way, the latest leak and the door now, then a day of sound levels, leaks and door openings](docs/dashboard.png)

*A day on the dashboard: how loud the room (orange) and the kitchen (blue)
were, whose sound reached the other side, and when the room's door was open
(yellow).*

Earshot watches two neighbouring areas, called A and B here. The detection
only compares the levels of the two, so it is not tied to a particular
layout. So far it has been installed in one place, a dorm: A is a room, B
is the shared kitchen, and the measurements below come from there. The
firmware joins only open Wi-Fi networks for now, as the dorm's is.

Three nodes, each a Seeed XIAO ESP32-S3 in a small box:

- **N1** on a wall in A, with an INMP441 I2S MEMS microphone and a red
  LED. The only node on Wi-Fi; it runs the detection and sends everything
  to the server.
- **N2** in B, the same microphone and LED. It sends its levels
  to N1 over encrypted ESP-NOW once a second and learns from N1's answer
  whether its LED should be on.
- **N3** on A's door, a reed switch. It sleeps and wakes on each
  opening and closing, sends the door's state to N1 at once, and reports
  its battery every 3 hours.

**Levels.** Each microphone node splits its sound into 6 octave bands,
125 Hz to 4 kHz, and keeps each band's mean level over 200 ms: 5 frames a
second, in dBFS. Those numbers are all that leaves the node. Each node's
own ESP-NOW exchange disturbs its microphone for a few tens of
milliseconds once a second; those milliseconds are left out of the frame,
and the frame is marked (`cut`).

**Detection** runs on N1, once a second, over the last 3 seconds of both
nodes:

1. Per band, the correlation of the two nodes' level envelopes, allowing
   a shift of one frame either way.
2. A match: the correlation reaches 0.7 in at least half of the bands. It
   must hold for 3 comparisons in a row, or come close (one or two in a
   row) 3 times within 30 seconds, which catches sounds in bursts such as
   speech, footsteps and knocks.
3. Direction: the louder side is the source. When the two sides differ by
   less than 12 dB, the source is probably neither area (a corridor, a
   neighbour) and nothing is recorded.
4. An event records its start (backdated to the first matching window),
   its end, the direction, and both sides' per-band levels and their
   difference, which is the partition's insulation for that sound.

The LED of the source area lights about 5 seconds after the sound starts
and goes out a few seconds after the event ends. All the settings above
are defaults; N1 reads them from a retained MQTT message, so they can be
tuned without a firmware update, and each event records which settings
made it. N1's verdict is a first pass: the levels are kept, so events can
be recomputed on the server when the thresholds improve.

**Uplink and server.** N1 publishes InfluxDB line protocol over MQTT over
WebSocket (TLS) to a VPS running Mosquitto, Telegraf, InfluxDB and Grafana
(`server/`), which keeps the data for 180 days. If the Wi-Fi or the server
is gone, N1 holds about six hours of messages and sends them when it is
back; it also records when its Wi-Fi and broker links go down and come
back, and the nodes record power cuts, so the three kinds of outage can be
told apart.

**Updates** come over the air: one firmware image for all three nodes,
each taking its role from its MAC address. The server announces a new
version to N1, which passes the announcement to N2 and N3 only once it
runs the version itself; each node downloads the image over HTTPS. A
version that does not confirm itself within 5 minutes rolls back and is
never tried again by that node.

**Power.** N1 and N3 have a LiPo cell, N2 an 18650 cell. Through a power
cut N1 and N2 keep detecting; below 3.3 V a node sleeps and resumes when
the cell recovers or USB comes back.

**The self-report app** (`app/`, Android) asks someone in A about detected
events: "was it you?" for A's sound heard in B, "did you hear it?" for B's
sound heard in A. The answers are the ground truth for the source and the
audibility threshold. The server asks at most one question every half hour,
about a leak picked at random. The phone never listens.

## The privacy bound

Per-band levels sent fast and fine enough can be turned back into
intelligible speech with a noise vocoder (Shannon et al., *Speech
recognition with primarily temporal cues*, Science, 1995: four bands were
enough for largely intelligible sentences). The band count and the frame
rate were therefore chosen by test, not by guess.

Free speech was recorded with the same INMP441s, reduced to 4, 6, 8 and 12
bands at 5, 10 and 20 frames a second, vocoded back to sound and listened
to, most reduced first, with a positive control near Shannon's condition
(4 bands at 100 frames a second). The node's filters are the test's
filters (`firmware/tools/bands.py`), and the test filtered forward and
backward, which is sharper, so it errs on the attacker's side. The most
anything was heard, over three takes:

| frames/s | 4 bands | 6 bands | 8 bands | 12 bands |
|---|---|---|---|---|
| 5 | nothing | nothing | nothing | a voice, no syllables |
| 10 | nothing | nothing | syllable rhythm | a voice |
| 20 | nothing | nothing | a voice | a few words |

A speech recogniser (Whisper small) recovered nothing of what was said
from any reduced file, controls included.

Recognising what was said is one attack; verifying a sentence already
known is a much easier one. With the sentence known, the listener could
follow parts of it at 6 bands and 10 frames a second by its syllable
rhythm, and nothing at 5. Sound rebuilt from the mounted nodes' stored data
agreed: no word at either rate, but at 10 frames a second the syllable
rhythm survived at the node beside the speaker, and at 5 nothing did. So
the nodes send 6 bands at 5 frames a second. Replaying detection on the
same data, 5 frames a second found about 94-97 % of the sound episodes
found at 10.

Limits: one listener, who was also the speaker (me), and no model trained
on band levels. Training can use what the levels hold better, but cannot
restore what they lack: at 5 frames a second nothing faster than 2.5 Hz
survives, while syllables come at about 4 to 6 a second.

The whole test: [docs/vocoder-test.md](docs/vocoder-test.md).

## Calibration

The two microphone nodes were measured side by side under pink noise,
then swapped, which separates the microphones from the spots. N2's
per-band corrections range from -2.0 to +4.3 dB and repeat within 0.5 dB.
They are stored beside the data rather than applied on the node, so the
raw levels stay as measured and a query adds them where the two nodes are
compared. Levels are dBFS: hours, days and areas compare
correctly, but absolute dB SPL is only approximate (about dBFS + 99 ± 3
for broadband noise, from two uncalibrated sound-meter apps; the
microphone's datasheet disagrees), so no panel shows dB SPL.

The whole measurement: [docs/calibration.md](docs/calibration.md).

## Running your own

Earshot needs a server with Docker and a hostname for each of its three
public services. It has been installed in one place so far, and what belongs
to that place is written in the code and has to be changed:

| What | Where |
|---|---|
| the hostnames | `firmware/src/uplink.cpp`, `firmware/src/ota.cpp`, `firmware/release.sh`, `server/compose.yaml` and the app's `Broker.kt` |
| the boards' MAC addresses | `firmware/src/node.cpp` |
| the words "room" and "kitchen" | the app's `strings.xml` (English and Turkish) and the titles and labels in `server/grafana/provisioning/dashboards/` |
| the dashboards' start date, quiet levels and time zone | `server/README.md`, "Dashboards and the alert" |

The data calls the two areas `room1` and `kitchen`. The names are only
labels: keeping them is simplest, since the firmware, the asker and the
dashboards' queries all have to agree on them.

1. **The server:** `server/README.md`, "Setup". `vps`, there and in
   `firmware/release.sh`, is the server's name in the laptop's ssh
   configuration.
2. **The wiring:**

   | Pin | N1 and N2 | N3 |
   |---|---|---|
   | D0 | battery voltage, halved by two 1 MΩ resistors, 100 nF to GND | the same |
   | D1 | the 5V pin, halved by two 1 MΩ resistors | the reed switch to GND, 1 MΩ to 3V3 |
   | D3 | the red LED through 220 Ω | |
   | D8, D9, D10 | the INMP441's SCK, WS and SD; its VDD to 3V3, its GND and L/R to GND | |

   A node tells mains from battery, and a full cell from an empty one, by
   these voltages: with a divider missing it may take its battery for empty
   and sleep.
3. **The firmware**, with PlatformIO: `pio run -t upload` in `firmware/`. A
   board that is not in `node.cpp` prints its MAC address over USB serial
   every 5 seconds; add it there and upload again. Then write the secrets
   with `provision.py`, whose first lines say how. The Wi-Fi network has to
   be open.
4. **The calibration**, before the nodes go up: `docs/calibration.md`.
5. **The app:** `app/README.md`, "Build and install" and "First start".

## Layout

- `firmware/`: the node firmware (PlatformIO), one image for all three
  nodes. Neither the repository nor the image holds any secrets:
  `provision.py` writes them into each node's flash over USB. `release.sh`
  publishes an update (`server/README.md`, "Releasing firmware");
  `tools/bands.py` generates the band filters.
- `server/`: the backend on the VPS (Mosquitto, Telegraf, InfluxDB,
  Grafana, and the program that asks the app's questions), its message
  format and how to set it up.
- `app/`: the Android self-report app.
- `docs/`: `decisions.md` records why Earshot is built the way it is;
  `vocoder-test.md` and `calibration.md` are the two measurements above.
- `tools/`: the scripts behind those two measurements.
- `bench/`: one-off tests for checking hardware on the breadboard. Not
  part of the node firmware.
  - `mic-test/`: reads an INMP441 over I2S and prints its level.
  - `uplink-test/`: joins Wi-Fi and publishes a heartbeat to the server
    over MQTT.
  - `espnow-test/`: N2 sends counted frames to N1 over ESP-NOW, and N1
    forwards them to the server with its own heartbeat.
  - `io-test/`: lights the RGB LED's pins in turn and reads the battery and
    USB-presence dividers.

## License

Copyright © 2026 Emre Yıldız

Earshot is free software, licensed under the
[GNU General Public License v3.0 only](LICENSE).
Code contributions are not accepted.
