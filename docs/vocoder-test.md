# The vocoder test

Can speech be recovered from the levels a node sends? This test set the number of
bands and the frame rate, the two numbers Earshot's privacy rests on
([decisions](decisions.md) D7, D24, D28).

In short: with 6 bands at 5 frames a second, no speech was heard in the rebuilt sound,
not even by a listener who knew the sentence. At 10 frames a second the words were gone
but the rhythm of the syllables was not, and that was enough to follow a known
sentence.

## Why levels are not harmless by themselves

A node sends no audio, only how loud each frequency band is, several times a second. A
noise vocoder turns such levels back into sound: it fills each band with noise and makes
the noise louder and quieter as the levels say. Shannon et al. (*Speech recognition with
primarily temporal cues*, Science, 1995) showed that four bands are enough for largely
intelligible speech, provided the levels follow the voice closely in time. So the
question is how many bands, and how many frames a second, are too few.

## Method

**Recordings.** Eight takes of free speech in Turkish, 5 seconds each, were recorded with
N1's own microphone in its closed box, and three of them were listened to: two at 20 to
30 cm, facing the box, and one a step or two away, louder, partly turned away and
walking. Speech right beside a node is the worst case for privacy; speech that has crossed
a wall is weaker.

**Reduction.** Each take was reduced to what a node would send, at 4, 6, 8, and 12 bands
and at 5, 10, and 20 frames a second. The bands divide 88 Hz to 5.7 kHz evenly on a
logarithmic scale; six of them are the octave bands from 125 Hz to 4 kHz. Every version
was then turned back into sound with a noise vocoder.

The filters are those of the nodes. The test runs them forward and backward, which makes
them sharper than on a node, so it favours the attacker.

**Listening.** The files were played from the most reduced to the least, so that no
clearer version could give the words away. Two controls came last: 4 bands at 100 frames
a second, close to Shannon's condition, and the clean recording. The doubtful files were
played several times, also at half speed.

**The listener** was also the speaker (me). The takes were listened to the morning after
they were recorded, and by then what had been said was forgotten. Knowing the voice still
makes recognising it easier, but the sentences were not known.

**A speech recogniser**, Whisper small, was given the same files.

## Results

What was heard, where the three takes differ in the order close / close / distant:

| frames/s | 4 bands | 6 bands | 8 bands | 12 bands |
|---|---|---|---|---|
| 5 | nothing | **nothing** | nothing | nothing / nothing / a voice |
| 10 | nothing | nothing | nothing / nothing / rhythm | a voice |
| 20 | nothing | nothing | a voice / rhythm / a voice | words / words / a voice |

- *rhythm*: the rhythm of syllables, without a voice
- *a voice*: recognisably human, without syllables
- *words*: a few right words; the rest were wrong but plausible ones that kept the number
  of syllables

| | close | close | distant |
|---|---|---|---|
| 4 bands, 100 frames/s | words | words | nothing |
| clean recording | understood | understood | understood |

In the close takes the control gave words, so there "nothing" means that the reduction
removed the speech, not that the recording was unusable. In the distant take the control
gave nothing at first; its sentence could be heard only after the clean recording.

**The recogniser** recovered nothing of what was said from any reduced file, the control
included. It returned nothing, one word over and over, or phrases Whisper is known to
invent on noise; now and then an invented sentence held a common word such as "bir" (a,
one). It transcribed the clean recordings in part. It is a weaker listener than a person
here, so its silence proves little by itself.

### When the sentence is known

Finding out what was said is one attack. Checking whether a certain sentence was said is
another, and easier. After the clean recordings, the listener played the reduced ones
again, knowing the words:

| | followed |
|---|---|
| 6 bands, 10 frames/s | the whole sentence in one take, a part of it in the other two |
| 6 bands, 5 frames/s (one close take) | nothing |
| 4 bands, 5 frames/s (the distant take) | nothing |

What carried the sentence was its rhythm: at 10 frames a second the syllables and pauses
still show, and at 5 they do not. This was the strongest hint possible, the listener's own
voice heard moments before. An attacker would usually have only a guess.

## The same test on the nodes' own data

The nodes first ran at 6 bands and 10 frames a second. Sound was rebuilt from one day of
the data they had stored, at that rate and at 5. The levels at 5 came from averaging the
energy of each pair of frames, which is what a node computes at that rate.

- **Controls:** a door and an impact were heard at the moments the data gives for them.
- **Speech near N1**, the listener's own, from a conversation no longer remembered, while
  moving around the room: at 10 frames a second the rhythm of syllables, and at half
  speed a voice, but no words. At 5, nothing. At N2, on the other side, nothing at either
  rate.

### What 5 frames a second costs

Detection was replayed over the same day at both rates, with the same rules. The replay
follows the firmware's algorithm; at 10 frames a second it gave 589 events where N1 had
logged 591. An episode is a run of events in one direction with less than two minutes
between them.

| | as stored | radio disturbance repaired |
|---|---|---|
| B to A: episodes found at 10 that were also found at 5 | 96.6 % | 94.1 % |
| A to B: episodes found at 10 that were also found at 5 | 93.6 % | 98.0 % |
| chance matches a day at 10 / at 5 | 1 / 3 to 5 | 1 / 7 |

The second column removes a disturbance the nodes' own radio left in the levels at the
time (D29). About 95 % had been set beforehand as the share worth keeping. Raising the
correlation threshold from 0.7 to 0.75 would bring the chance matches down, but it loses
10 % of the episodes in one direction and 28 % in the other.

## What was chosen

**6 bands at 5 frames a second.** Fewer bands would weaken the insulation figure, which is
computed per octave band. More frames let a known sentence be followed, and the detection
loses little without them.

## Limits

- One listener, untrained, and also the speaker.
- Three short recordings, one voice, one language.
- No model was trained on band levels. Training can use what the levels hold better than
  an ear can, but it cannot restore what they lack: at 5 frames a second nothing faster
  than 2.5 Hz survives, while syllables come at about 4 to 6 a second.
- The levels still show when there was sound, how loud, and for how long. The test is
  about what was said, not about whether someone spoke.

## Repeating it

The recordings are not in the repository. With a board running `bench/mic-test/` and
[uv](https://docs.astral.sh/uv/) installed, from the repository's root:

```sh
mkdir takes
# With PlatformIO's Python; once per take: take1.wav, take2.wav, ...
python bench/mic-test/record.py /dev/ttyACM0 takes/take1.wav

uv run --no-project --with numpy --with scipy python -I tools/vocoder-test/vocode.py takes vocoded
uv run --no-project --python 3.13 --with faster-whisper python -I tools/vocoder-test/asr.py vocoded tr
```

`vocode.py` writes one folder per take, with the files numbered in listening order. Listen
to them before running the recogniser: it prints the words of the clean recording too.
