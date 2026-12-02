# Module 4: Mobile Application

## Overview

This module is the companion mobile application (React Native / Expo) for the wireless knee goniometer system. It connects to the ESP32 over Bluetooth Classic SPP and shows both knee angles live on two gauges. It also sends the zero calibration (`Z`), start (`S`) and pause (`P`) commands, records sessions on the phone and exports them as CSV. A built-in simulated ESP32 lets the whole app run without hardware.

For the screen-by-screen specification, see [docs/SCREENS.md](docs/SCREENS.md).

## Features

- **Live dashboard:** Two semicircular gauges (left and right encoder), 0°–150°, with color zones (red 0–30°, green 30–120°, blue 120–150°). Below them: min / max / ROM per leg, the live data rate (target 50 Hz) and the lost packet counter.
- **Bluetooth Classic SPP:** Device scan with RSSI, paired-device list, runtime permission handling, and automatic reconnect (up to 5 attempts, 2 s apart) that resumes the stream.
- **Packet validation:** 28-byte little-endian packets with CRC-16/CCITT-FALSE, stream resynchronization after corrupted bytes, and sequence-gap based loss counting.
- **Remote control:**
  - **`Z` (Zero):** 1-second press-and-hold, so it cannot be triggered by accident.
  - **`S` (Start):** Starts the 50 Hz stream, the session timer and recording.
  - **`P` (Pause):** Pauses the stream. Pressing `S` again continues the same session.
  - **End & Save Session:** Stops the stream and saves the recording to History.
- **Session history:** Saved sessions with a per-leg angle-vs-time chart, min / max / mean / ROM, CSV export through the Android share sheet, and delete.
- **Settings:** Auto-connect to the last device on launch, degrees / radians for numeric read-outs, storage usage and "Delete All Sessions", and an About section.
- **Simulation mode:** A mock ESP32 that produces real 28-byte packets at 50 Hz with a squat-like motion. It is the default data source and works in Expo Go.

## Technology Stack

| Area | Choice |
|---|---|
| Framework | Expo SDK 58, React Native 0.88 (New Architecture), React 19 |
| Language | TypeScript (strict) |
| Bluetooth | `react-native-bluetooth-classic` `1.73.0-rc.17` (pinned exactly) |
| Graphics | `react-native-svg` (gauges and charts) |
| Storage | `expo-file-system` (CSV files and a JSON index in the app's document folder) |
| Export | `expo-sharing` |
| Tests | Jest (`jest-expo`) and React Native Testing Library |

## Project Structure

```text
module4_mobile_app/
├── index.ts                  # Entry point
├── app.json                  # Expo config, Android permissions, config plugins
├── plugins/                  # Expo config plugins (Bluetooth library build fix)
├── docs/SCREENS.md           # Screen specification
└── src/
    ├── App.tsx               # Tab navigation (Connect, Dashboard, Control, History, Settings)
    ├── config/               # Protocol, gauge, UI, Bluetooth and recording constants
    ├── protocol/             # CRC-16, packet decode, stream parser, command encoding
    ├── data/                 # DataSource interface, mock ESP32, TelemetryClient
    ├── services/             # Bluetooth SPP source, device discovery, permissions
    ├── telemetry/            # Live metrics (rate, loss, range) and session clock
    ├── recording/            # Session recorder, CSV format, statistics, chart decimation
    ├── storage/              # Session and settings stores (file and in-memory)
    ├── settings/             # Settings model and validation
    ├── state/                # TelemetryContext: app-wide state and actions
    ├── components/           # AngleGauge, HoldButton, SessionChart
    ├── screens/              # The five screens
    ├── utils/                # Formatting, base64, event emitter
    └── testing/              # Test helpers (fake Bluetooth source, render helper)
```

### Data flow

```text
DataSource (MockEsp32Source | BluetoothSppSource)
   │  raw bytes in arbitrary chunks
   ▼
TelemetryClient ── PacketStreamParser (header search, CRC check, loss count)
   │  decoded packets, connection state
   ▼
TelemetryContext ── LiveMetrics, SessionClock, SessionRecorder, settings
   │
   ▼
Screens
```

All protocol values live in `src/config/protocol.ts`. If the team changes the packet format, the device name or the command terminator, only that file needs to change.

## Getting Started

### Requirements

- Node.js 22.13 or newer (tested with Node.js 24)
- For Bluetooth: an Android phone with USB debugging, JDK 17 and the Android SDK (see [Android development build](#android-development-build))

### Install

```bash
cd module4_mobile_app
npm install
```

### Run in simulation (Expo Go)

```bash
npx expo start
```

Scan the QR code with Expo Go. Expo Go cannot load the Bluetooth library, so the app runs with the mock ESP32 only. Everything else (dashboard, control, recording, history, settings) works.

### Android development build

Bluetooth needs a development build that includes the native module:

```bash
npx expo run:android
```

This generates the `android/` folder (gitignored), builds the app, installs it on the connected phone and starts Metro. After the first build, JavaScript changes only need:

```bash
npx expo start --dev-client
```

Rebuild with `npx expo run:android` only after adding or updating a native dependency.

## Scripts

| Command | What it does |
|---|---|
| `npm start` | Start Metro (`expo start`) |
| `npm run android` | Build and run the Android development build |
| `npm run typecheck` | TypeScript check (`tsc --noEmit`) |
| `npm run lint` | ESLint (`eslint-config-expo`) |
| `npm test` | Run all tests |
| `npm run verify` | Typecheck, lint and test in one go. Run before every commit. |
| `npm run test:coverage` | Tests with a coverage report in `coverage/` (gitignored) |

`test:coverage` fails if coverage drops below 85% statements, 75% branches, 80% functions or 85% lines.

## Recorded Data

Sessions are saved in the app's document folder under `sessions/`. Each session is one CSV file named `session_YYYYMMDD_HHMMSS.csv`, plus an entry in `sessions/index.json`. The CSV columns match the first six columns of the Module 2 desktop export, so the same analysis scripts can read both:

```text
timestamp_ms,seq,left_count,right_count,left_angle,right_angle
```

- `timestamp_ms` is the ESP32 timestamp; angles are in degrees with 3 decimals.
- Recording is capped at 1 hour (180,000 samples). A longer session is saved up to the cap and marked as cut off.
- The angle unit setting does not affect the CSV; it is always degrees.
- If `index.json` is damaged, it is kept as `index.corrupt.json` and the list is rebuilt from the CSV files; CSV files missing from the index (for example after a crash) are added back. Rebuilt sessions are labelled "Recovered", and their duration is the span of the timestamps, so it includes any pauses.

## Security & Privacy

The recorded knee angles are health-related data, so the app keeps them on the phone and asks for as little as possible.

- **Local only.** Sessions and settings live in the app's private document folder. The app makes no network requests (the `INTERNET` permission is only used by the development server). Data leaves the phone only when the user exports a CSV through the share sheet.
- **No cloud backup.** `android.allowBackup` is `false`, so Android does not copy sessions or the last device address to Google Drive or to a new phone.
- **Delete All really deletes.** "Delete All Sessions" removes the whole `sessions/` folder, including files the index does not list.
- **Permissions.**

  | Permission | Android | Why |
  |---|---|---|
  | `BLUETOOTH_CONNECT` | 12+ | List paired devices and connect |
  | `BLUETOOTH_SCAN` (`neverForLocation`) | 12+ | Find nearby devices; not used to derive location |
  | `ACCESS_FINE_LOCATION` | 11 and older only | Required by older Android for Bluetooth discovery |
  | `BLUETOOTH`, `BLUETOOTH_ADMIN` | 11 and older only | Legacy Bluetooth access |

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

`npm run verify` runs about 200 tests. They cover the protocol (CRC, packet decode, chunked and corrupted streams), the mock and Bluetooth sources (with a fake Bluetooth source), reconnect, recording and CSV round trips, storage (including index recovery and validation), settings, permissions, config plugins, and every screen.

### Real-device checklist

Run this with the ESP32 firmware before a demo or a release.

**Connection**
- [ ] The Connect tab shows the permission prompt on first use; after allowing it, no warning remains. On Android 12+ only "Nearby devices" is asked, never location.
- [ ] With Bluetooth turned off, the warning and the "Turn On" button appear.
- [ ] Scan finds `ESP32_GONIOMETER` with the "Goniometer" tag and an RSSI value.
- [ ] Tapping the device connects; the banner turns green.

**Streaming**
- [ ] `S` starts the stream; both gauges move with the encoders.
- [ ] Data rate stays at 48 Hz or more over a **5-minute** run.
- [ ] Lost packets stay below 1% of all packets over the same run.
- [ ] `P` stops the stream; the gauges hold their last value.
- [ ] Holding `Z` for 1 second zeroes both angles; a short tap does nothing.

**Reconnect**
- [ ] Power-cycle the ESP32 while streaming: the banner shows "Reconnecting...", then the stream continues without restarting the session.
- [ ] Keep the ESP32 off: after 5 attempts the app shows disconnected and saves the recording.

**Recording and history**
- [ ] End & Save Session adds the session to History with the correct duration.
- [ ] The chart shows both legs for a long (10 minute or more) session, not a flat line.
- [ ] Export CSV opens the share sheet; the file opens in a spreadsheet with the six columns above.
- [ ] Delete Session removes it from the list.

**Settings**
- [ ] Radians changes the numeric read-outs on Dashboard and History; the gauge scale stays in degrees.
- [ ] With auto-connect on, closing and reopening the app connects to the last device.
- [ ] Forget Device clears the device and turns auto-connect off.
- [ ] Delete All Sessions asks for confirmation and empties History.

## Open Decisions

These are waiting for a team decision. Each is a single constant in `src/config/`.

- **Command terminator:** whether commands are sent as `Z` or `Z\n` (`COMMAND_TERMINATOR`, currently none).
- **Simultaneous connections:** whether the desktop app and the phone can be connected at the same time, and which one controls `S` / `P`.
- **iOS:** the app is built and tested on Android only. Bluetooth Classic SPP on iOS needs MFi-certified hardware, so iOS would only run in simulation mode.
