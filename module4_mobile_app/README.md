# Module 4: Mobile Application

## Overview

This module is the companion mobile application (React Native / Expo) for the wireless knee goniometer system. It connects to the ESP32 over Bluetooth Classic SPP, shows both knee angles live and sends the zero (`Z`), start (`S`) and pause (`P`) commands. Like the Module 2 desktop app, it can also measure the knee with the phone camera (MediaPipe Pose), compare the camera angle with the encoder (MAE, RMSE, bias, Bland-Altman) and show the person as a 2D and a 3D figure. Movements can be copied and are scored out of 10. Sessions are recorded on the phone, belong to a person if one is chosen, and are exported as an Excel report, a text report or CSV in the Module 2 format. A built-in simulated ESP32 and a simulated camera let the whole app run without hardware.

For the screen-by-screen specification, see [docs/SCREENS.md](docs/SCREENS.md).

## Features

- **Dashboard tab:** both knee angles as numbers with their range, a 2D figure, six live charts (angles, camera minus encoder, ankle, raw counts, count velocity, Bland-Altman), of which each can fill the screen, min / max / ROM per leg, target repetitions with a vibration on each rep, and the buttons Zero, Start / Pause and Record. Zero is sent only while both knees keep still: the app waits, checks the result and shows since when the zero is set.
- **Camera tab:**
  - **Phone camera:** the camera preview runs in a web view with MediaPipe Pose (Tasks Vision 1.3.0, lite or full model, front or back camera) and draws all 33 landmarks over the image.
  - **Simulated:** a synthetic camera that reads the encoder angle with a 2° bias, 1.5° noise and a 40 ms delay, for demos without a person in front of the phone.
  - Measured leg (auto picks the leg facing the camera, or left / right), knee and ankle angle, median + Butterworth smoothing, latency compensation, raw or smoothed metrics.
  - **Encoder and camera:** the camera angle paired with the encoder angle of the same leg at the same instant, a 5-second window (MAE, RMSE, bias, valid pairs) and session statistics (bias, 95% limits of agreement, RMSE, peak flexion and the difference at the peak).
  - **2D and 3D figure:** the whole body follows the camera landmarks; only the knee angles are measured. With "Knees from the encoders" on, the knee bend comes from the goniometer. The 3D figure is the character of the desktop program with its muscles, drawn by the same C code and shaders. A switch shows both figures from the side or from the front; pinch to zoom, double tap to reset.
  - **Camera guide:** where the camera has to stand and what to set, with drawings.
- **Movements tab:** a library of movements. A mini 3D figure shows the movement; "Try it" compares the knees and the body with it and gives points out of 10. New movements are recorded from the camera and the encoders and are exchanged as `.kgmove` files with the desktop program.
- **People:** a code, and if wanted a name, the affected knee, body measures and notes. The next recordings belong to the chosen person. The data stay on the phone; names never go into file names or to the board.
- **Connect tab:** data source (simulator or Bluetooth), device scan with RSSI, permission and Bluetooth-off handling, automatic reconnect (5 attempts, 2 s apart), live encoder settings (stream rate, glitch filter, brace ratio, counting direction, clamp; the same `R` / `F` / `G` / `D` / `C` line commands as Module 2) and link health (rate, lost packets, CRC errors, resyncs).
- **Recordings on the device (Connect tab):** the ESP32 records without the phone; the app lists, starts, stops and fetches these recordings, saves them in the History, checks its copy and only then lets the device delete it. A broken transfer goes on where it stopped. See [docs/board_recording.md](../docs/board_recording.md).
- **History tab:** saved sessions, all of them or those of the chosen person with their progress, an angle-vs-time chart (encoders and camera), min / max / mean / ROM, the encoder-camera agreement with a Bland-Altman plot, export as Excel, text or CSV, and delete.
- **Settings tab:** auto-connect, last device, degrees / radians, storage use and "Delete all sessions", and an About section.
- **Packet validation:** 28-byte little-endian packets with CRC-16/CCITT-FALSE, stream resynchronization after corrupted bytes, and sequence-gap based loss counting.

## Technology Stack

| Area | Choice |
|---|---|
| Framework | Expo SDK 58, React Native 0.88 (New Architecture), React 19 |
| Language | TypeScript (strict) for the app, C for the calculations (`core/`, shared with the other modules) |
| C from TypeScript | Local Expo module `modules/knee-goniometer`: Kotlin and JNI on the phone, WebAssembly in the browser and in Jest |
| Bluetooth | `react-native-bluetooth-classic` `1.73.0-rc.17` (pinned exactly) |
| Camera and pose | `react-native-webview` page with the camera (`getUserMedia`) and MediaPipe Tasks Vision |
| 3D | WebGL 2 in a web view: C code (WebAssembly) and shaders of the desktop program (`module2_desktop/src/view3d`) |
| Graphics | `react-native-svg` (charts, 2D figure, Bland-Altman plot) |
| Storage | `expo-file-system` (CSV files and a JSON index in the app's document folder) |
| Reports | `core/report` with libxlsxwriter, through the local module `modules/session-report` |
| Export | `expo-sharing`; a download in the browser |
| Tests | Jest (`jest-expo`) and React Native Testing Library |

## Project Structure

```text
module4_mobile_app/
├── index.ts                  # Entry point
├── app.json                  # Expo config, Android permissions, config plugins
├── plugins/                  # Expo config plugins (Bluetooth library build fix)
├── web/                      # Web view pages: camera + MediaPipe, 3D figure (figure3d/)
├── modules/knee-goniometer/  # libkg for the app: C layer, JNI, Kotlin, WebAssembly loader
├── modules/session-report/   # core/report for the app: Excel and text reports
├── scripts/                  # Web pages, C code as WebAssembly, packing of the 3D character
├── docs/SCREENS.md           # Screen specification
└── src/
    ├── App.tsx               # Tabs (Connect, Dashboard, Camera, Movements, History, Settings)
    ├── config/               # Protocol, Bluetooth, recording, UI and MediaPipe constants
    ├── protocol/             # Packets, stream parser, Z/S/P and line commands (calls libkg)
    ├── data/                 # DataSource interface, mock ESP32, TelemetryClient
    ├── board/                # Recordings on the device: requests (calls libkg), files, transfer
    ├── services/             # Bluetooth SPP source, device discovery, permissions
    ├── telemetry/            # Live metrics, zeroing (calls libkg), link health, chart series, session clock
    ├── pose/                 # Landmarks, leg tracking (calls libkg), smoothing levels
    ├── comparison/           # Encoder history, camera pairing, agreement statistics (calls libkg)
    ├── figure/               # Pose of the 2D and 3D figures (calls libkg), simulated camera
    ├── movement/             # Movement library, demonstration, trying and recording (calls libkg)
    ├── people/               # Persons and their store
    ├── recording/            # Session recorder, CSV format, reports, statistics
    ├── storage/              # Session and settings stores (file and in-memory)
    ├── settings/             # Settings model and validation
    ├── state/                # TelemetryContext, MotionContext and the camera pipeline
    ├── components/           # Charts, camera views, figures, dialogs, UI primitives, tab bar
    ├── screens/              # The six screens and their parts
    ├── theme/                # Colours, type scale, spacing
    ├── generated/            # Built pages, WebAssembly and 3D character (not all are committed)
    ├── utils/                # Formatting, base64, event emitter
    └── testing/              # Test helpers (fake Bluetooth source, render helpers, mocks)
```

### Data flow

```text
DataSource (MockEsp32Source | BluetoothSppSource)
   │  raw bytes in arbitrary chunks
   ▼
TelemetryClient ── PacketStreamParser (header search, CRC check, loss count)
   │  decoded packets, connection state
   ▼
TelemetryContext ── LiveMetrics, LinkStats, SeriesStore, SessionClock, SessionRecorder, settings
   │
   ├──────────────► Connect, Dashboard, Movements, History, Settings
   │
   ▼  encoder angles
MotionContext ◄── camera web view (MediaPipe landmarks) | simulated camera
   │  MotionPipeline: measured leg, smoothing, pairing at (capture time − latency)
   ▼
Camera tab (picture, 2D / 3D figure, agreement), Movements, camera columns of the recording
```

All protocol values live in `src/config/protocol.ts`. If the team changes the packet format, the device name or the command terminator, only that file needs to change.

### Calculations in C

Packets, link health, zeroing, pairing, agreement statistics, joint angles, filters, the poses and drawings of the figures, the movements and their score, device commands and CSV rows are calculated by `libkg`, the C library in `core/` that the firmware and the desktop programs use too. `modules/knee-goniometer/cpp/kg_mobile.c` offers it to the app with one call per chunk of bytes, per camera frame or per block of CSV rows. The state of a C object is a `Float64Array` that belongs to JavaScript, so nothing has to be freed by hand.

| Where | How the C code runs |
|---|---|
| Android | `libkgmobile.so`, compiled by Gradle (CMake, NDK) and called through JNI |
| `expo start --web`, Jest | WebAssembly, compiled by `npm run build:kg` |

`npm install` and `npm test` run `build:kg` by themselves; it takes about a minute and a half after a change in `core/`, `cpp/`, `web/figure3d/figure3d.c` or `module2_desktop/src/view3d` and nothing otherwise. The compiler is the npm package `@yowasp/clang` (about 100 MB, development only), so no other compiler is needed. A function added to `kg_mobile.h` also needs its line in `kg_mobile_jni.c`, `LibKg.kt`, `KneeGoniometerModule.kt` and `src/LibKg.ts`; `bridge.test.js` fails if one is missing.

The web view pages cannot reach JNI. The 3D figure therefore has its C code as WebAssembly in the page, and `flexionAngle()` in `src/pose/kneeAngles.ts`, which the camera page needs, stays TypeScript.

### Web view pages

The camera page (`web/poseCamera.ts`) and the 3D figure (`web/figure3d.ts`) are TypeScript files bundled by esbuild into `src/generated/webBundles.ts`. The character, its C code and its shaders are built from `module2_desktop` into `src/generated/figureAssets.ts` by `npm run build:kg`. After changing anything in `web/` or `src/pose/`, run:

```bash
npm run build:web
```

`npm run verify` fails if the committed bundle is out of date. The MediaPipe runtime (wasm, about 15 MB) and the pose model (5.5 MB lite, 9 MB full) are downloaded from the CDN the first time the camera starts and are then served from the web view cache, so the first start needs internet.

### 3D figure

The app has no 3D model of its own. `scripts/build-figure.js` compiles `web/figure3d/figure3d.c` together with `module2_desktop/src/view3d` (character file, joints, muscles, camera, places of the labels), takes the shaders from `scene_shaders.hpp` and packs `module2_desktop/assets/character.kgm` to about a quarter of its size. `web/figure3d/scene.ts` repeats only the WebGL calls of the desktop's `SceneRenderer`. The page needs WebGL 2; without it the app says so and offers the 2D figure. A slow phone draws with a lower resolution.

## Getting Started

### Requirements

- Node.js 22.13 or newer (tested with Node.js 24)
- For Bluetooth: an Android phone with USB debugging, JDK 17 and the Android SDK (see [Android development build](#android-development-build))

### Install

```bash
cd module4_mobile_app
npm install
```

### Run in simulation (browser)

```bash
npx expo start --web
```

This runs the app in a desktop browser with the mock ESP32. The phone camera there uses the computer's webcam. The web build keeps sessions, persons, movements and settings in memory only: they are gone when the page is closed. Exports are downloaded.

Expo Go cannot run the app: it does not contain the C library. On a phone use the APK or the development build below; both also have the mock ESP32. There is no iOS version of the C module.

### Android development build

The C library and Bluetooth need a development build that includes the native modules:

```bash
npx expo run:android
```

This generates the `android/` folder (gitignored), builds the app, installs it on the connected phone and starts Metro. After the first build, JavaScript changes only need:

```bash
npx expo start --dev-client
```

Rebuild with `npx expo run:android` only after a change in `core/`, `modules/` or `app.json`, or after adding or updating a native dependency.

### Release APK (GitHub Actions)

The workflow `.github/workflows/mobile-apk.yml` builds an installable APK on a Linux runner, so no Android SDK is needed on the team's computers. Push a tag named `mobile-v<version>`:

```bash
git tag mobile-v1.0.0
git push origin mobile-v1.0.0
```

It runs `npm run verify`, builds the release APK (arm64-v8a and armeabi-v7a) and publishes it as a pre-release on the repository's Releases page. "Run workflow" on the Actions tab builds it without a release (the APK is kept as a workflow artifact). The APK is signed with the Expo template's debug key: it installs on any phone that allows unknown sources, but it is not a Play Store build.

## Scripts

| Command | What it does |
|---|---|
| `npm start` | Start Metro (`expo start`) |
| `npm run android` | Build and run the Android development build |
| `npm run typecheck` | TypeScript check (`tsc --noEmit`) |
| `npm run lint` | ESLint (`eslint-config-expo`) |
| `npm test` | Run all tests |
| `npm run build:web` | Rebuild the web view bundles (`src/generated/webBundles.ts`) |
| `npm run build:kg` | Compile `libkg`, the reports and the 3D figure to WebAssembly if their C code changed (also part of `npm install` and `npm test`) |
| `npm run check:web` | Fail if the committed web bundles are out of date |
| `npm run verify` | Bundle check, typecheck, lint and test in one go. Run before every commit. |
| `npm run test:coverage` | Tests with a coverage report in `coverage/` (gitignored) |

`test:coverage` fails if coverage drops below 85% statements, 75% branches, 80% functions or 85% lines.

## Recorded Data

Sessions are saved in the app's document folder under `sessions/`, persons and movements in folders beside it. Each session is one CSV file named `session_YYYYMMDD_HHMMSS[_CODE[_TASK]].csv`, plus an entry in `sessions/index.json`. The columns are the same as the Module 2 desktop export, camera columns included, so the same analysis scripts read both:

```text
timestamp_ms,seq,left_count,right_count,left_angle,right_angle,camera_side,camera_angle,camera_ankle,visibility,valid_flag
```

- The camera cells are empty when the camera is off or its latest frame is older than 1.5 frame intervals.
- `camera_angle` is the raw (unsmoothed) camera knee angle; `valid_flag` is 1 when the measured leg was visible enough.
- Files from older app versions with only the six encoder columns are still read.
- `timestamp_ms` is the ESP32 timestamp; angles are in degrees with 3 decimals.
- A recording starts and ends with the Record button; Start and Pause only control the stream. If the app goes to the background, a running recording is ended and saved.
- Recording is capped at 1 hour (180,000 samples). A longer session is saved up to the cap and marked as cut off.
- The angle unit setting does not affect the CSV; it is always degrees.
- If `index.json` is damaged, it is kept as `index.corrupt.json` and the list is rebuilt from the CSV files; CSV files missing from the index (for example after a crash) are added back. Rebuilt sessions are labelled "Recovered", and their duration is the span of the timestamps, so it includes any pauses.

## Security & Privacy

The recorded knee angles are health-related data, so the app keeps them on the phone and asks for as little as possible.

- **Local only.** Sessions, persons, movements and settings live in the app's private document folder. The only network requests download the MediaPipe runtime and pose model the first time the camera starts. Camera frames are processed on the phone and never stored or sent; only the landmark coordinates reach the app. Data leaves the phone only when the user exports a recording or a movement through the share sheet. A report contains the name of the person only if the switch in the export dialog is on; the CSV contains only the code, in its file name.
- **No cloud backup.** `android.allowBackup` is `false`, so Android does not copy sessions or the last device address to Google Drive or to a new phone.
- **Delete all really deletes.** "Delete all sessions" removes the whole `sessions/` folder, including files the index does not list.
- **Permissions.**

  | Permission | Android | Why |
  |---|---|---|
  | `BLUETOOTH_CONNECT` | 12+ | List paired devices and connect |
  | `BLUETOOTH_SCAN` (`neverForLocation`) | 12+ | Find nearby devices; not used to derive location |
  | `ACCESS_FINE_LOCATION` | 11 and older only | Required by older Android for Bluetooth discovery |
  | `BLUETOOTH`, `BLUETOOTH_ADMIN` | 11 and older only | Legacy Bluetooth access |
  | `CAMERA` | all | Camera pose estimation on the Camera tab, asked when the camera starts |

  Location is limited to Android 11 and older by `plugins/withLegacyLocationPermission.js`. Storage and overlay permissions added by dependencies are removed with `android.blockedPermissions` in `app.json`.
- **Bluetooth link.** The SPP socket is opened with `secure: true`: the link is encrypted and the phone must be paired with the ESP32.
- **Untrusted input.** Bytes from Bluetooth are only accepted as CRC-checked 28-byte packets, and a malformed chunk is dropped without crashing the app. Stored files (`settings.json`, `index.json`) are validated field by field when read, and CSV paths are built only from validated session ids.
- **Dependency audit.** `npm audit` reports moderate advisories in `minimatch` and `glob`. They come from build and test tools (`jest`, `@expo/fingerprint`) and are not part of the app installed on the phone. `npm audit fix --force` would downgrade Expo and Jest and break the project, so they are accepted until Expo ships updated tooling. Re-run `npm audit --omit=dev` after every Expo upgrade.

## Windows Build Notes

These problems came up when building on Windows and are already handled in the repository or the local setup.

1. **Environment variables.** Set `JAVA_HOME` to a JDK 17 install and `ANDROID_HOME` to the Android SDK (for example `%LOCALAPPDATA%\Android\Sdk`). Add `%ANDROID_HOME%\platform-tools` to `PATH` so `adb` works. Gradle uses `JAVA_HOME`, so another Java version earlier on `PATH` is fine.
2. **`BuildConfig` error in `react-native-bluetooth-classic`.** Android Gradle Plugin 8 no longer generates `BuildConfig` for libraries, and the library needs it ("cannot find symbol BuildConfig"). The config plugin `plugins/withBluetoothClassicBuildConfig.js`, registered in `app.json`, turns it back on during prebuild. Nothing to do by hand.
3. **"Filename longer than 260 characters" in the C++ build.** The ninja 1.10.2 shipped with the SDK's CMake 3.22.1 does not support long paths, even when Windows long paths are enabled. Replace `%ANDROID_HOME%\cmake\3.22.1\bin\ninja.exe` with ninja 1.12.1 or newer from the [official releases](https://github.com/ninja-build/ninja/releases) and keep the old file as a backup. Mapping the project to a short drive letter with `subst` does **not** work: Gradle fails with "different roots".
4. **After a failed native build**, delete the generated folders before trying again:

   ```powershell
   Remove-Item -Recurse -Force android, node_modules\expo-modules-core\android\.cxx
   ```

5. **Phone not reaching Metro over USB:** run `adb reverse tcp:8081 tcp:8081`.

## Testing

### Automated tests

`npm run verify` runs about 440 tests. The calculations in them are the real C code, as WebAssembly. They cover the protocol (packet decode, chunked and corrupted streams, line commands), the mock and Bluetooth sources (with a fake Bluetooth source), reconnect, zeroing, recording and CSV round trips, reports, persons, storage (including index recovery and validation), settings, permissions, config plugins, knee and ankle angles, filters, camera pairing and agreement statistics, the pose of the figures, the movements with their score, and every screen.

### Real-device checklist

Run this with the ESP32 firmware before a demo or a release.

**Connection**
- [ ] The Connect tab shows the permission prompt on first use; after allowing it, no warning remains. On Android 12+ only "Nearby devices" is asked, never location.
- [ ] With Bluetooth turned off, the warning and the "Turn On" button appear.
- [ ] Scan finds `ESP32_GONIOMETER` with the "Goniometer" tag and an RSSI value.
- [ ] Tapping the device connects; the banner turns green.

**Streaming**
- [ ] `S` starts the stream; both angles and the figure move with the encoders.
- [ ] Data rate stays at 48 Hz or more over a **5-minute** run.
- [ ] Lost packets stay below 1% of all packets over the same run.
- [ ] `P` stops the stream; the read-outs hold their last value.
- [ ] Zero while a knee moves: the app waits. As soon as both keep still, both angles become zero and "set" with the time appears.

**Reconnect**
- [ ] Power-cycle the ESP32 while streaming: the banner shows "Reconnecting...", then the stream continues without restarting the session.
- [ ] Keep the ESP32 off: after 5 attempts the app shows disconnected and has saved the recording.
- [ ] After switching the ESP32 off and on, the zero is shown as not set.

**Recording and history**
- [ ] Record, then Stop: the session appears in History with the correct duration; the stream runs on.
- [ ] Put the app into the background during a recording: it is saved, and the app says so on return.
- [ ] The screen stays on during a recording.
- [ ] The chart shows both legs for a long (10 minute or more) session, not a flat line.
- [ ] Export as Excel, text and CSV opens the share sheet; the files open on a computer.
- [ ] Delete session removes it from the list.

**Device settings**
- [ ] Apply with a new stream rate changes the rate shown under Link health.
- [ ] Flipping a direction changes the sign of that leg's angle.

**Camera and simulation**
- [ ] Phone camera asks for the camera permission, then shows the image with the 33 landmarks within a few seconds (internet needed the first time).
- [ ] Side view of a squat: the camera angle follows the encoder; the 5-second RMSE stays under about 5°.
- [ ] The 2D and 3D figures follow the whole body from the side and from the front, and their knees bend with the encoders. The 3D figure moves without jerks.
- [ ] Movements: try the example, record a movement, share it and open it in the desktop program.
- [ ] A recording made with the camera on has filled camera columns in the CSV, and History shows the agreement and the Bland-Altman plot.

**Settings**
- [ ] Radians changes the numeric read-outs on Dashboard and History; charts stay in degrees.
- [ ] With auto-connect on, closing and reopening the app connects to the last device.
- [ ] Forget device clears the device and turns auto-connect off.
- [ ] Delete all sessions asks for confirmation and empties History.

## Open Decisions

These are waiting for a team decision. Each is a single constant in `src/config/`.

- **Command terminator:** whether commands are sent as `Z` or `Z\n` (`COMMAND_TERMINATOR`, currently none).
- **Simultaneous connections:** whether the desktop app and the phone can be connected at the same time, and which one controls `S` / `P`.
- **iOS:** the app is built and tested on Android only. Bluetooth Classic SPP on iOS needs MFi-certified hardware, so iOS would only run in simulation mode.
