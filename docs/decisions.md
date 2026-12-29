# Decisions

Design decisions and the reasoning behind them, numbered upward from D1 in
chronological order.

The point of this file is not to record *what* was decided — the code shows that.
It is to record *why*, and what was rejected, so neither gets re-litigated later.

**Rules:**

- Numbers are append-only. They are never reused, reshuffled, or retired. A decision
  that is later reversed keeps its number; the reversal is a new entry that names
  what it supersedes.
- Wording may be edited; what an entry decided and why may not. A changed
  decision is a new entry.
- Code comments cite entries as `docs/decisions.md D9`.
- Every entry carries a **Status**. `Implemented` means the system does this today.
  `Decided` means the reasoning is settled but nothing is built yet — those entries
  must not be read as descriptions of current behaviour.

**Terms:**

- **A, B** — the two neighbouring areas Earshot watches. In the first installation
  A is a dorm room and B the shared kitchen (`room1` and `kitchen` in the data).
- **N1, N2** — the microphone nodes in A and in B.
- **N3** — the node on A's door.
- **Frame** — one set of per-band levels, the smallest unit a node sends.
- **Event** — a detected leak: one area's sound reaching the other area's node.

---

## D1 — 2026-10-28 — Leakage is measured passively

**Status:** Implemented

**Decision:** Earshot measures the sounds that occur anyway. It plays no test
signal.

**Why:** The question is what really leaks in daily life. A test signal answers a
different one: how much a partition lets through when it is measured on purpose.

**Rejected:** active measurement with a test signal.

---

## D2 — 2026-10-28 — No audio leaves a node

**Status:** Implemented

**Decision:** A node computes levels from its microphone and sends only those. Audio
is not recorded, and sounds are not categorized or labelled.

**Why:** A sensor that watches over privacy must not harm it. Whether a sound crosses
a wall can be answered without knowing what the sound was.

---

## D3 — 2026-10-28 — Two microphone nodes and a door node

**Status:** Implemented

**Decision:** N1 listens in A, N2 in B, and N3 reports A's door with a reed switch.
All three are Seeed XIAO ESP32-S3 boards.

**Why:** Comparing two areas takes one microphone in each. The door changes what
passes between them, so its state is measured directly instead of being inferred. The
board has Wi-Fi, ESP-NOW, I2S, deep sleep, and LiPo charging, which covers all three
roles with one part.

**Rejected:** five or six nodes; a LoRa mesh (the radio module could not be bought
locally, and there was no time to import it).

---

## D4 — 2026-10-29 — Only N1 joins Wi-Fi

**Status:** Implemented; superseded in part by D22 (N2 and N3 join Wi-Fi to download
an update)

**Decision:** N2 and N3 speak only ESP-NOW, to N1. N1 joins Wi-Fi and sends the data
of all three. N2 and N3 follow N1's channel and search for it when it moves.

**Why:** ESP-NOW reaches only nodes on the same channel. The network has several
access points on different channels, so two nodes joined to different ones could not
hear each other. Staying off Wi-Fi also saves N2's and N3's batteries and frees them
from the network's outages.

---

## D5 — 2026-10-29 — N1 has a battery as well

**Status:** Implemented; superseded in part by D14 (a power cut puts the nodes to
sleep), restored by D25

**Decision:** N1 runs on USB and carries a 400 mAh LiPo cell, the same as N3's, which
the board keeps charged. In a power cut N1 goes on measuring and keeps the data until
it can be sent.

**Why:** ESP-NOW needs no access point, so N1 and N2 can work together while the
network is down. Power cuts are short, so a small cell is enough, and one cell type
keeps the build simple.

---

## D6 — 2026-11-07 — The backend runs on an existing VPS

**Status:** Implemented

**Decision:** Mosquitto, InfluxDB, and Grafana run on a VPS that was already in use,
under Docker Compose. Their ports are bound to the loopback interface only.

**Why:** The VPS is always on and costs nothing extra. Compose keeps Earshot apart
from what else runs there and removes it in one step.

**Rejected:** a Raspberry Pi; Oracle Cloud's free tier (it reclaims idle machines,
and this one would look idle); Google Cloud's trial (it asked for a payment upfront).

---

## D7 — 2026-11-16 — The privacy bound is two numbers

**Status:** Implemented; refined by D24 (the number of bands) and D28 (the frame
rate)

**Decision:** The privacy claim is stated as the number of bands and the number of
frames a second a node sends. The starting point is octave bands at about 10 frames
a second; the final values come from a test.

**Why:** "No recording" alone guarantees nothing. Band levels sent fast enough can be
turned back into intelligible speech: four bands were enough in Shannon et al.,
*Speech recognition with primarily temporal cues*, Science, 1995.

---

## D8 — 2026-11-16 — A leak is found by comparing envelopes, not spectra

**Status:** Implemented; refined by D18 (the direction) and D19 (what counts as a
match)

**Decision:** N1 correlates the two nodes' levels over time, band by band, and allows
for a small time shift. For matched sound, the level difference per band is the
partition's insulation. The two microphones are calibrated against each other, side
by side.

**Why:** A partition lets low frequencies through more easily than high ones, by
roughly 6 dB an octave, so a sound's spectrum changes on the way. How each band rises
and falls survives. One mechanism then gives both the detection and the insulation.
A difference between two nodes needs only their relative calibration, and what their
identical boxes do to the sound cancels out.

**Rejected:** matching the spectrum heard at one node with the spectrum at the other.

---

## D9 — 2026-11-16 — N1 uses the open network, and the data goes over TLS

**Status:** Implemented

**Decision:** N1 joins the dorm's open Wi-Fi network. MQTT runs over TLS.

**Why:** The encrypted university networks come from the same access points, so they
offer no better coverage. They would put a personal university password into a node's
flash, and their encryption ends at the access point. The open network needs no
credentials, and TLS protects the data on it and beyond it.

**Rejected:** the university networks.

---

## D10 — 2026-11-16 — ESP-NOW is encrypted, and keys stay out of the repository

**Status:** Implemented

**Decision:**

- Data between the nodes goes in encrypted, unicast ESP-NOW frames.
- The ESP-NOW keys and N1's MQTT password are never committed.
- The keys lie unencrypted in each node's flash. No eFuse is burned to change that.

**Why:** ESP-NOW does not pass through the access point, so TLS does not cover it, and
anyone in radio range can capture it. It carries the band levels, the most sensitive
data in the system. A committed key is a far likelier leak than someone reading a
node's flash, and an ESP-NOW key opens nothing but Earshot's own link.

**Rejected:** flash encryption (it burns eFuses irreversibly, a poor trade with three
boards and no spares).

---

## D11 — 2026-11-17 — Leakage is measured in both directions

**Status:** Implemented

**Decision:** Every event carries its direction, A to B or B to A. N1's LED lights
for A's sound reaching B. N2 gets an LED too, for B's sound reaching A, and N1 tells
it when to light.

**Why:** Two questions matter equally: does ordinary speech in A reach B, and does
noise in B reach A. The same comparison answers both, and only someone in B can act on
B's noise, so B needs its own LED.

---

## D12 — 2026-11-26 — Telegraf carries MQTT into InfluxDB

**Status:** Implemented

**Decision:** Telegraf subscribes to the broker and writes to InfluxDB.

**Why:** It is a short configuration file instead of a program, with no reconnecting
or crash handling to maintain.

**Rejected:** a small service of our own, unless messages ever need computing before
they are stored.

---

## D13 — 2026-11-26 — MQTT runs over WebSocket through the existing tunnel

**Status:** Implemented

**Decision:** The VPS already runs a Cloudflare Tunnel. Earshot adds its routes to it:
MQTT over WebSocket on port 443 under one hostname, Grafana under another.

**Why:** The tunnel carries WebSocket, no port has to be opened on the VPS, and port
443 is open on nearly every network. Separate hostnames let security rules be relaxed
for the nodes alone.

**Rejected:**

- MQTT over TLS on port 8883: the tunnel carries plain TCP only with extra software on
  the client, and many networks block the port.
- A tunnel of Earshot's own: its routes and DNS records live at Cloudflare as well, so
  it is no easier to remove, and it would be one more internet-facing program to keep
  up to date.

---

## D14 — 2026-11-26 — A power cut puts the nodes to sleep

**Status:** Implemented; supersedes D5 in part (N1 no longer measures through a cut);
superseded in part by D25 (the nodes sleep only when N1's battery runs low, and N3 is
not involved)

**Decision:**

- When N1 loses USB power, it tells N2 and N3, and all three go to deep sleep. N1
  wakes when the power returns.
- N2 and N3 wake every 10 minutes and ask N1 whether to go on.
- When N1 stops answering for several minutes, N2 goes to the same sleep by itself.

**Why:** The access points lose their power too, so nothing reaches the server, and N2
would drain its cell for nothing. A sleeping node's radio is off, so N1 cannot wake
it: the sleeper has to ask. The last rule covers N1 failing before it can tell the
others.

---

## D15 — 2026-12-06 — The self-report app is one more MQTT client

**Status:** Implemented; refined by D23 (what it asks) and D27 (when it asks)

**Decision:**

- An Android app asks about detected events and sends the answers over MQTT.
- It has no microphone permission. An answer is a category and a time, nothing else.
- An answer can be corrected. Every answer is a new record, and the latest one for a
  question counts.

**Why:** The microphones cannot tell who made a sound or whether a person heard it;
only a person can. MQTT keeps one path into the database for the nodes and the phone,
and opens no new public endpoint.

**Rejected:** an HTTP endpoint, unless handling the questions outgrows a queue.

---

## D16 — 2026-12-09 — The LEDs are red only

**Status:** Implemented

**Decision:** The LEDs are RGB, but only their red channel is wired, on N1 and N2.
Green and blue have no role.

**Why:** Each LED already has one meaning (D11): this area's sound reaches the other
one. Someone in A hears B's sound without a light, and whether they heard a
particular one is a question for the app (D15), not for a colour. Leaving the two
channels out also saves two resistors and about five joints per board.

---

## D17 — 2026-12-14 — N2 sends all the time

**Status:** Implemented

**Decision:** N2 sends every frame, one packet a second, whether its area is loud or
quiet. N1 stamps each packet with its own clock and answers with the state of N2's
LED.

**Why:** Leaked sound arrives quiet. A node that sent only when its own area was loud
would drop exactly the leak. With N1's stamp, N2 needs no clock of its own.

**Rejected:** sending only when the area is loud.

---

## D18 — 2026-12-14 — The louder side is the source

**Status:** Implemented; refines D8

**Decision:** The area whose node hears the sound louder is the source. When the two
differ by less than 12 dB, nothing is recorded.

**Why:** A sound heard about equally by both nodes probably comes from neither area:
a corridor, a neighbour, outside. In a bench log, a source about equally far from both
nodes differed by up to 10 dB.

**Rejected:** telling the source by which node hears it first. Sound crosses between
the areas in 10 to 20 ms, far less than a frame, and the samples that would show it
are never kept (D2).

---

## D19 — 2026-12-14 — A match must hold, or nearly hold repeatedly

**Status:** Implemented; refines D8

**Decision:**

- Once a second, N1 compares the last 3 seconds of both nodes, with a shift of one
  frame either way.
- A match that holds for three comparisons in a row starts an event. So do three
  shorter ones within 30 seconds.
- The event's start is set back to its first matching window.
- These settings, the 12 dB of D18, and the thresholds are defaults. N1 reads changes
  from a retained MQTT message, and every event records which settings made it.

**Why:** In a bench log of unrelated sounds, single comparisons matched by chance about
78 times a day; three in a row, about once. The LED lights about 5 seconds late in
exchange, but the recorded time does not suffer. The second rule is for sounds that
come in bursts, such as speech, footsteps, and knocks, each too short to hold; it adds
less than one chance event a day. The right thresholds are known only once the nodes
are up, and a message is a smaller risk than a firmware update.

---

## D20 — 2026-12-14 — Everything is stored, as measured

**Status:** Implemented; no dashboard panel compares the nodes band by band yet, which is
where the calibration comes in

**Decision:** Every frame of both nodes goes to the server, with the events, the
door's state, and each node's status, as time series. Levels are stored uncalibrated.
The calibration is stored beside them and applied in the query.

**Why:** N1's verdict is a first pass. With the frames kept, events can be computed
again when the thresholds improve, and a better calibration corrects past data too.
What the stored frames can reveal is bounded by D7.

---

## D21 — 2026-12-14 — N3 sends every change of the door at once

**Status:** Implemented

**Decision:** N3 sleeps, wakes on each opening and closing, and sends the door's
current state at once. Every 3 hours it reports even if the door has not moved.

**Why:** Each change wakes N3 anyway, so collecting changes to send later would save
little, and N1's stamp on arrival is more exact than N3's sleep clock, which drifts.
Sending the state instead of the change lets the next message correct a lost one.
Without the regular report, a door that stays closed and a dead node look the same.

---

## D22 — 2026-12-14 — Every node downloads its own updates

**Status:** Implemented; supersedes D4 in part (N2 and N3 join Wi-Fi for a download)

**Decision:**

- One firmware image serves all three nodes; each takes its role from its MAC address.
- The server announces a version to N1. N1 announces it to N2 and N3 once it runs the
  version itself. Each node downloads it over HTTPS.
- Secrets are written into a node's flash over USB, never into the image.
- A new version must confirm itself within minutes, or the node returns to the old
  one. N1 confirms once it reaches both the broker and the update server; N2 and N3
  once N1 answers them.

**Why:** The nodes are on the walls, so an update must never need a cable. The reasons
for D4 are about data sent all the time and do not hold for a rare download of a few
minutes; for data, D4 stands. An image without secrets can be downloaded without a
password. N1 checks the update server because a version that broke updates alone would
otherwise confirm itself, and no later one could repair it.

**Rejected:**

- N1 passing the image on over ESP-NOW: at 250 bytes a frame, an image of more than a
  megabyte would need its own protocol for order, gaps, and checks.
- Signed images through secure boot: like flash encryption, it burns eFuses (D10).

---

## D23 — 2026-12-14 — The app's question depends on the direction

**Status:** Implemented; refines D15; refined by D27 (a fourth answer to "did you hear
it?")

**Decision:** The app's user is in A.

- For B's sound reaching A, the app asks "did you hear it?": yes, no, or not sure.
- For A's sound reaching B, it asks "was it you?".
- A button reports "I heard something just now" without a question.

**Why:** Someone in A can say whether they heard B, but not whether B heard them. The
answers to the first question set the level above which a person hears a leak, in the
microphones' own units, so no absolute calibration is needed. The app asks only about
detected events, so the button is the only way to learn of the missed ones.

---

## D24 — 2026-12-16 — Six octave bands

**Status:** Implemented; refines D7

**Decision:** A node sends 6 octave bands, from 125 Hz to 4 kHz.

**Why:** Recorded speech was reduced to different numbers of bands and frame rates,
turned back into sound, and listened to. With 6 bands nothing was heard at up to 20
frames a second. At 10 frames a second, 8 bands let the rhythm of syllables through
and 12 bands a voice.

**Rejected:** fewer bands (they would weaken the insulation figure, which is computed
per octave band).

---

## D25 — 2026-12-16 — Detection goes on through a power cut

**Status:** Implemented; supersedes D14 in part (a cut alone puts no node to sleep)
and so restores D5; refined by D30 (how much data N1 keeps)

**Decision:**

- In a power cut N1 and N2 go on detecting on their batteries, and N1 keeps the data
  until the network is back.
- When N1's cell falls to 3.3 V, N1 tells N2 to sleep and then sleeps itself.
- Any node on battery sleeps below 3.3 V and goes on above 3.5 V or on USB.
- The rest of D14 stands: N2 asks N1 every 10 minutes whether to go on, and sleeps by
  itself when N1 stops answering. N3 works as usual.

**Why:** The LEDs are for the people in the two areas, and they need neither the
network nor the server. Only the server is out of reach in a cut, and the data can
wait. The 3.3 V floor protects the cells. What N1 has not sent before it sleeps is
lost, and so is a door change while it sleeps; the next one carries the state (D21).

---

## D26 — 2026-12-17 — N1 leaves a weak access point

**Status:** Implemented; refined by D32 (where it goes after a drop)

**Decision:** N1 reads its signal once a minute. When the last five readings average
below -68 dBm, it looks for other access points and moves if one is at least 8 dB
stronger.

**Why:** N1 stayed on whatever access point it joined at boot, and a boot scan can
pick a weak one. On such a one it sent more slowly than it measured, and data piled
up. In a day and a half of readings, five-minute averages told the weak access points
from the good one every time, while single readings overlapped. A scan loses a second
or two of sound for good and a slow move only delays data, so scans are kept rare.

**Rejected:** five weak readings in a row. It was tried first, and readings that
hovered around the limit never set it off.

---

## D27 — 2026-12-17 — Questions are grouped by how long a person remembers

**Status:** Implemented; refines D15 and D23; superseded in part by D31 (one question at a
time, not everything pending)

**Decision:**

- Events in the same direction a few minutes apart get one question, and the answer
  counts for each of them.
- Notifications come at most about every 30 minutes and carry everything pending.
  "Did you hear it?" is asked soon; "was it you?" can wait longer.
- Notifications make no sound and no vibration, at any hour.
- "Did you hear it?" gets a fourth answer, "no idea", for someone who was asleep or
  away.
- An unanswered question leaves the list after 24 hours. A late answer still counts,
  with its delay known.

**Why:** What limits an answer is memory. A faint sound is forgotten within the hour;
what one was doing is remembered for hours. A "no" given for a time spent asleep would
read as "too quiet to hear" and distort the threshold of D23, so it needs an answer of
its own.

**Rejected:** waiting until a group holds several events (a single one would wait for
hours); quiet hours (no fixed window fits every night, and a silent notification wakes
no one).

---

## D28 — 2026-12-20 — Five frames a second

**Status:** Implemented; refines D7

**Decision:** A node sends 5 frames a second, each the mean over 200 ms, instead of
10.

**Why:** At 10 frames a second nobody could make out unknown speech, but a listener who
knew the sentence could follow it by the rhythm of its syllables. At 5 that rhythm is
gone, in the recordings and in sound rebuilt from the nodes' own data. The detection
pays little: replayed on a day of stored data, 5 frames a second found about 94 to
97 % of the sound episodes found at 10. Chance matches rise from about one a day to
between three and seven.

**Rejected:** staying at 10; raising the correlation threshold to bring the chance
matches down (it loses too many real ones).

---

## D29 — 2026-12-20 — The radio's own disturbance is left out of the frames

**Status:** Implemented

**Decision:** A node knows when its radio exchanges ESP-NOW packets. It leaves the
milliseconds around each exchange out of the frame's level and records how many it
left out.

**Why:** Once a second, the exchange between N1 and N2 made one frame louder in the
lowest bands, by up to 11 dB. Each node's loud frame fell at its own moment, which
lowered the correlation of real leaks: with those frames repaired, detection at 10
frames a second found about 20 % more events. Leaving out only the disturbed part
keeps the rest of the frame's sound, and the record shows which levels do not cover a
whole frame.

**Rejected:**

- Replacing the whole frame with the mean of its neighbours: at 5 frames a second it
  would throw away a fifth of the sound.
- A faster ESP-NOW rate: it shortens the disturbance at the cost of range, and does
  not remove it.
- Less transmit power on N2: it helps N2 only.
- A filter on the microphone's supply: it means opening the boxes and calibrating
  again.

---

## D30 — 2026-12-20 — N1 keeps six hours of data and records why it was cut off

**Status:** Implemented; refines D25; refined by D32 (why Wi-Fi was lost)

**Decision:** N1 keeps about six hours of unsent data in its memory, instead of about
one. It also records when its links to the Wi-Fi network and to the broker go down and
come back.

**Why:** An outage of the network or the server can last longer than an hour. Together
with the record of power cuts, the two links tell the outages apart: no power, no
Wi-Fi, or no server. A gap in the data then has a cause and is not mistaken for
silence.

---

## D31 — 2026-12-22 — At most one question every half hour, picked at random

**Status:** Implemented; supersedes D27 in part (a notification no longer carries
everything pending)

**Decision:**

- Events in the same direction less than 5 minutes apart are one group.
- Every half hour, one question is asked about one of the groups that ended since the
  last time. When there are several, it is picked at random and the others are not asked
  about. The rest of D27 stands.

**Why:** On a day with 591 events, groups with gaps of up to 2 minutes would have meant
166 questions, and with gaps of up to 5 minutes 81, more than anyone answers. With one
every half hour it is about 38. The choice is random because always asking about the
loudest leak would leave the quiet ones unknown and shift the audibility threshold of
D23.

**Rejected:** wider gaps. At 10 minutes some groups last over two hours, and one answer
about two hours says nothing about a single sound.

---

## D32 — 2026-12-23 — After a Wi-Fi drop N1 returns to the same access point first

**Status:** Implemented; refines D26 and D30

**Decision:**

- When N1 loses Wi-Fi, it first tries the access point it was on. If that fails, it scans
  every channel and joins the strongest, and goes on doing so until it is in.
- N1 records the reason the network gives for each drop.
- A new firmware version drops Wi-Fi once on purpose and confirms itself (D22) only after
  it has come back.

**Why:** Over two days, 92 of 97 drops came 30.6 or 31.2 minutes after N1 had joined. That
regularity points to the network ending the connection on a timer, which N1 cannot
prevent; the recorded reason will tell. What it can do is return quickly. Scanning every
channel took N1 off the one N2 sends on, which cost a second or two of N2's frames each
time, and now and then ended on a weak access point. The access point N1 has just left is
still there.

The Wi-Fi library's own reconnecting is not used: it gives up on reasons it does not know,
which would leave N1 offline until its next restart. The first real drop comes half an
hour after an update, long after the version has confirmed itself, so without the
rehearsal a version that cannot come back would never be rolled back.

**Rejected:** staying with one access point for good (it can disappear or grow weak, D26).

---

## D33 — 2026-12-23 — Two dashboards, kept as files

**Status:** Implemented; superseded in part by D36 (what Earshot finds is split in
two by time)

**Decision:**

- One dashboard tells what Earshot finds: the sound, the leaks, the door, the answers.
  Another tells whether the nodes are well.
- Both are JSON files in the repository, which Grafana loads and cannot save over.
- The first shows nothing from before the nodes were in their places.

**Why:** Someone who wants to know what leaks does not need battery voltages, and they
would bury the story. As files, the dashboards come with the project: anyone who sets it
up gets them, and so does a rebuilt server. Earlier data comes from tests on a desk,
which is another setup.

---

## D34 — 2026-12-23 — Sound is shown above a quiet night, not in dB SPL

**Status:** Implemented

**Decision:** The dashboard shows how far each area is above its own level on a quiet
night, averaged over the six bands. No panel shows dB SPL.

**Why:** The nodes' own unit, dBFS, tells a reader nothing. Decibels above quiet do, and
the microphones measure that difference reliably.

**Rejected:** an approximate dB SPL. It rests on two uncalibrated sound-meter apps, and
the microphone's datasheet disagrees with them by about 20 dB.

---

## D35 — 2026-12-23 — A silent node is reported on Telegram

**Status:** Implemented

**Decision:** Grafana sends a Telegram message when N1 or N2 has sent nothing for 10
minutes, or N3 for 7 hours, and another when the node is back.

**Why:** The nodes run unattended, and a gap in the data cannot be filled afterwards. N3
reports every 3 hours, so 7 hours means it missed two reports.

**Rejected:** e-mail, which would need a mail service of its own.

---

## D36 — 2026-12-29 — Every panel shows the time picked at the top

**Status:** Implemented; supersedes D33 in part (one dashboard for what Earshot finds)

**Decision:**

- What Earshot finds is split by time. "Earshot" opens with the last 24 hours: the
  counts, the sound, the leaks and the door. "Earshot, week" opens with seven days,
  today included: the sound, the leaks hour by hour, and the answers.
- On both, every panel follows the time picker. The only exceptions say so in their
  titles: the latest leak and the door now.
- A direction without a leak is shown as empty, not left out.
- Going from one dashboard to another does not carry the picked time along.

**Why:** On one page, some panels followed the picker while others kept to today, to
seven days or to the whole record. Picking another time changed only part of the page,
and two counts of the same leaks could differ, since one began at midnight and the
other 24 hours ago.

**Rejected:** carrying the picked time along. The week would open with a single day.
