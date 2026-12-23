# Earshot app

The self-report app asks its user, who lives in the room, about the leaks the
nodes detect:

- the kitchen's sound reached the room: "did you hear it?" The answers tell
  how loud a leak has to be for a person to hear it.
- the room's sound reached the kitchen: "was it you?" The answers are ground
  truth for the source.

Both take "not sure" (could have known) and "no idea" (asleep or away); the
second also "might be my roommate", for a sound of the room's all the same. A
button records "I heard something just now", for sounds the nodes missed. The
phone never listens: the app has no microphone permission and holds nothing
but questions, answers and those moments.

## How it works

The app is one more MQTT client of the server's broker (see
`../server/README.md` for the topics and formats):

- It connects over WebSocket with a persistent session, so questions
  published on `phone/questions` while the phone is away wait in the broker.
- A visit connects, takes the waiting questions, publishes what is not yet
  sent to `earshot/phone/selfreport`, and disconnects. Visits run on opening
  the app, after an answer or a press of the button, and about every 15
  minutes by an alarm, which also wakes a sleeping phone and survives the app
  being swiped away. Every start of the app sets the alarm, and an hourly
  WorkManager job has the app started again after the phone restarts.
- A question covers one or more events close together, and its answer is
  written for each of them.
- An answer can be corrected; each answer is a new line, and the latest one
  for a question counts. Tapping the chosen answer again changes nothing.
- A question leaves the phone 24 hours after the time it asks about.
- The notification is silent at any hour.
- The broker password is typed into the settings and kept in the app's
  private storage, excluded from backups.

On phones whose battery saving stops background work, the settings screen
asks for the exemption from battery optimisation. Some phones also have
their own setting for which apps may start by themselves and run in the
background; the app has to be allowed there too.

## Build and install

Requires a JDK with `javac` (the one bundled with Android Studio works:
`<android-studio>/jbr`) and the Android SDK, whose path goes in an
untracked `local.properties` as `sdk.dir=...`.

```sh
export JAVA_HOME=<android-studio>/jbr
./gradlew assembleRelease testDebugUnitTest lintDebug
adb install -r build/outputs/apk/release/Earshot-release.apk
```

The app is never published, so the release build is signed with the debug key
of the machine that builds it. Do not use a debug build day to day: anyone
with USB debugging access to the phone can read the broker password out of
it, and it scrolls less smoothly.

## First start

Until a broker password is saved, the app opens on its settings.

1. **URL:** filled in with the address of the server this app was written for
   (`DEFAULT_URL` in `Broker.kt`). With a server of your own, change it before
   typing a password, or the password goes to the wrong server.
2. **User and password:** `phone`, and the password it was given in
   `../server/README.md`, "Setup", step 2.
3. **Delivery:** allow notifications and background checks.

Questions come once N1 has recorded a leak, at most one every half hour. To
try the way without one: `../server/README.md`, "Asking the phone a question
by hand".

The questions name the room and the kitchen. For other areas, change
`asked_heard`, `asked_mine` and `answer_roommate` in
`src/main/res/values/strings.xml` and `values-tr/strings.xml`.

## Design

Taken from eyildizemre.com and Varaka, dark only:

- A near-black ground (`#0D0D0F`), raised surfaces in `#16161A` with a
  `#2A2A31` hairline, warm off-white text (`#E8E4DC`), muted grey for
  secondary text (`#8A8792`).
- One accent, amber `#E8A13A`, for what can be acted on and what is chosen;
  errors in `#E3806A`.
- Serif type throughout (the system's serif); section names and quiet
  actions in small capitals with wide tracking.
- Corners of 4 dp; buttons outlined, the chosen one in the accent over a
  faint fill. A faint accent line under the header.
- The mark: a source and three arcs of sound, fading with distance.
