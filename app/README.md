# Earshot app

The self-report app: for a detected event it asks "did you make sound in
this interval?", and the answer is ground truth for whether the source was
the phone's owner. The phone never listens: the app has no microphone
permission and holds nothing but questions and answers.

## How it works

The app is one more MQTT client of the server's broker (see
`../server/README.md` for the topics and formats):

- It connects over WebSocket with a persistent session, so questions
  published on `phone/questions` while the phone is away wait in the broker.
- A visit connects, takes the waiting questions, publishes the answers not
  yet sent to `earshot/phone/selfreport`, and disconnects. Visits run every
  15 minutes through WorkManager (its shortest period), on opening the app
  and after an answer, and survive the app being swiped away.
- An answer can be corrected; each answer is a new line, and the latest one
  for a question counts. Tapping the chosen answer again changes nothing.
- The broker password is typed into the settings and kept in the app's
  private storage, excluded from backups.

On phones whose battery saving stops background work, the settings screen
asks for the exemption from battery optimisation.

## Build and install

Requires a JDK with `javac` (the one bundled with Android Studio works:
`<android-studio>/jbr`) and the Android SDK, whose path goes in an
untracked `local.properties` as `sdk.dir=...`.

```sh
export JAVA_HOME=<android-studio>/jbr
./gradlew assembleDebug testDebugUnitTest lintDebug
adb install -r build/outputs/apk/debug/Earshot-debug.apk
```

The app is installed as a debug build only; it is never published.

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
