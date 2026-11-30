# Mobile UI Screen Specifications

This document outlines the user interface screens, layout requirements, data flows, and state interactions for the companion mobile application.

The app has five bottom tabs in this order: **Connect**, **Dashboard**, **Control**, **History**, **Settings**. It opens on Connect. Each section below lists the specified elements and then, under *Implementation*, how the current app behaves.

All screens share one state container (`src/state/TelemetryContext.tsx`). It owns the data source, the connection state, live metrics, the session clock, recording and settings, so switching tabs never interrupts a stream or a recording.

---

## 1. Connection Screen

### Objective
Enables scanning, discovery, and pairing with the ESP32 hardware (`ESP32_GONIOMETER`) over Bluetooth Classic SPP.

### Key UI Elements
- **Scan Button:** Initiates / terminates Bluetooth discovery.
- **Discovered Device List:** Displays device names, MAC addresses, and RSSI signal indicators.
- **Connection Status Banner:** Top status indicator (Red: Disconnected, Yellow: Connecting, Green: Connected).
- **Permissions Warning:** Prompts for Bluetooth scanning and location runtime permissions if not granted.

### Implementation
- **Data source selector:** *Simulation* (built-in mock ESP32, the default) or *Bluetooth*. Bluetooth is disabled in Expo Go, where the native module is not available.
- **Status banner:** red / yellow / green as specified. Yellow also covers "Connection lost. Reconnecting..." during automatic reconnect.
- **Permissions:** Android 12+ asks for `BLUETOOTH_CONNECT` and `BLUETOOTH_SCAN`; older versions ask for location. If permission was refused, the warning offers "Open Settings".
- **Bluetooth off:** a warning with a "Turn On" button that opens the system enable dialog.
- **Device list:** shows the paired devices when the screen opens; "Scan" replaces them with the devices found nearby, with RSSI. `ESP32_GONIOMETER` is tagged "Goniometer" and always sorted to the top, then devices by signal strength; paired devices are tagged "Paired". Tapping a device selects it and connects.

---

## 2. Live Dashboard Screen

### Objective
Displays high-visibility real-time angular flexion telemetry for rapid field assessment.

### Key UI Elements
- **Semicircular Dynamic Gauge (0°–150°):** Color-coded ranges:
  - $0^\circ - 30^\circ$: Red / Warning (Hyperextension / Terminal Extension)
  - $30^\circ - 120^\circ$: Green (Normal Functional Range of Motion)
  - $120^\circ - 150^\circ$: Blue (Deep Flexion)
- **Numerical Angle Readout:** Large digital display showing instantaneous angle to 1 decimal place (e.g. `87.4°`).
- **Telemetry Health Indicators:** Live sample rate display (~50 Hz) and dropped packet counter.
- **ROM Min / Max Trackers:** Displays minimum and maximum flexion angles recorded during the active session.

### Implementation
- **Two gauges side by side**, one per encoder (Left, Right). Values outside 0–150° are clamped on the dial but shown unclamped in the read-out.
- **Read-out:** one decimal in degrees (`87.4°`) or three decimals in radians (`1.525 rad`), following the Settings unit. The dial scale always stays in degrees.
- **Health:** "Data Rate: N Hz (Target: 50 Hz)" over a 1-second window, and the lost packet count from sequence-number gaps.
- **Range table:** Min, Max and ROM for each leg, with a "Reset Range" button.
- **Status line:** tells the user what to do next when the stream is paused, reconnecting or disconnected.
- The screen refreshes every 100 ms; packets are processed at the full 50 Hz in the background.

---

## 3. Remote Control Screen

### Objective
Dispatches single-byte calibration and session recording commands to the ESP32 firmware.

### Key UI Elements
- **Zero Calibration Button (`'Z'`):** Orange button. Requires a 1-second press-and-hold to prevent accidental triggers. Transmits `'Z'` to set current posture as $0.0^\circ$.
- **Start Recording Button (`'S'`):** Green button. Transmits `'S'` to initiate high-speed telemetry streaming and starts the session timer.
- **Pause Recording Button (`'P'`):** Red button. Transmits `'P'` to halt transmission.
- **Session Stopwatch:** Displays elapsed active capture time (`HH:MM:SS`).

### Implementation
- **Device card:** the active source and device, with Connect / Disconnect. In Bluetooth mode a device must first be chosen on the Connect tab.
- **`Z`:** press-and-hold with a fill animation; released early, nothing is sent. Screen readers get a "long press" action instead.
- **`S`:** the first `S` starts a new recording; `S` after `P` continues the same session.
- **`P`:** pauses the stream and the stopwatch. Paused time is not counted.
- **Recording indicator:** "● REC" with the number of recorded samples.
- **End & Save Session:** sends `P` if streaming, saves the recording to History and resets the stopwatch and range. If the connection drops for good, the recording is saved automatically.
- Command buttons are disabled while not connected.

---

## 4. Session History Screen

### Objective
Stores and visualizes historical recording sessions cached locally on device storage.

### Key UI Elements
- **Session List:** Chronological card list showing date, task type, duration, and peak Range of Motion (ROM).
- **Session Detail View:**
  - Angular trajectory vs. time line chart.
  - Summary metrics: Mean angle, Peak angle, ROM ($\theta_{max} - \theta_{min}$).
- **Export Action:** Exports session data in CSV format via the native OS share sheet.

### Implementation
- **List:** newest first; each card shows date and time, duration, source and peak ROM. The detail view adds the sample count. *Task type is not recorded yet*: the protocol has no field for it and no task selection exists in the app.
- **Chart:** angle vs. time for both legs. Long sessions are reduced to at most 300 points per leg with min-max decimation, so peaks and valleys stay visible.
- **Metrics:** Min, Max, Mean and ROM per leg, lost packets, and a warning if the recording hit the 1-hour cap.
- **Export CSV:** shares `session_YYYYMMDD_HHMMSS.csv` through the Android share sheet. Columns: `timestamp_ms, seq, left_count, right_count, left_angle, right_angle` (same as the first six columns of the Module 2 export).
- **Delete Session:** removes the session after a confirmation.

---

## 5. Settings Screen

### Objective
Configures app preferences, units, connection timeouts, and storage management.

### Key UI Elements
- **Auto-Connect Toggle:** Automatically connects to the last paired device on launch.
- **Unit Selector:** Toggle between Degrees (°) and Radians (rad).
- **Storage Management:** Clear cached session logs and display local disk footprint.

### Implementation
- **Connection:** the auto-connect switch and the last used device, with "Forget Device" (which also turns auto-connect off). The last data source and device are restored on every launch; auto-connect additionally connects to that device.
- **Display:** Degrees / Radians for numeric read-outs (Dashboard, History). Gauge scales, charts and CSV files always use degrees.
- **Storage:** number of saved sessions and their size, with "Delete All Sessions" behind a confirmation. Deleting removes the whole sessions folder, so no session file stays on the phone.
- **About:** app version, device name, link type, packet format, encoder resolution, project, university and advisor.
- **Connection timeouts** are not user settings. Reconnect uses fixed values (5 attempts, 2 s apart) in `src/config/bluetooth.ts`.
- Settings are stored as `settings.json` in the app's document folder. A missing or corrupt file falls back to the defaults.
