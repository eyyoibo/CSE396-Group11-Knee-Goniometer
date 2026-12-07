# Mobile UI Screen Specifications

This document describes the screens of the companion mobile application: what each screen is for, what it shows and how it behaves.

The app has five bottom tabs in this order: **Live**, **Motion**, **Device**, **History**, **Settings**. It opens on Live. A status strip at the top of every tab shows the source, the connection state, the packet rate against the target, the loss percentage and the session timer.

Two state containers are shared by all screens, so switching tabs never interrupts a stream, the camera or a recording:

- `src/state/TelemetryContext.tsx`: the data source, the connection, live metrics, link health, chart series, the session clock, recording and settings.
- `src/state/MotionContext.tsx`: the camera source (phone camera or simulated), the camera pipeline (`src/state/motionPipeline.ts`), the encoder-camera comparison and the pose feed of the 2D and 3D figures.

Hidden tabs stay mounted but are hidden from screen readers.

---

## 1. Live

### Objective
The measurement screen: both knee angles at a glance, with the commands needed to run a session.

### Elements
- **Notices:** "Not connected." with a Connect button (opens the Device tab), "Connection lost. Reconnecting." and "Stream paused. Press Start to measure."
- **Angle read-outs:** left and right knee, one decimal in degrees (`87.4°`) or three decimals in radians, following Settings. The transmitted value is shown as it is, so a negative value means hyperextension or a direction setting that needs flipping on the Device tab.
- **Figure:** the 2D figure driven by the encoders (or by the camera body when the camera is on). Drag a shank to bend that knee in the simulator; double tap or "Release" hands it back to the encoder.
- **Charts:** a 10-second live chart with four views: *Angles* (both encoders and the camera trace, dashed), *Camera Δ* (camera minus encoder), *Counts* (raw encoder counts) and *dN* (count change per packet).
- **Range of motion:** min, max and ROM per leg, with "Reset".
- **Target angle:** a target from 10° to 150° in 10° steps per leg. Each time the knee passes the target and comes back, the repetition count goes up and the phone vibrates. "Reset count" clears it.
- **Recording:** subject and task labels (used in the file name) and the sample count.
- **Command dock:** "Hold to zero" (`Z`, 1-second press-and-hold with a fill animation; released early, nothing is sent), Start / Pause (`S` / `P`), and "Save" (sends `P` if streaming and saves the session to History). Commands are disabled while not connected.

---

## 2. Motion

### Objective
Measure the knee with the phone camera, compare it with the encoders and show the movement as a 2D or 3D figure, as the Module 2 desktop app does.

### Elements
- **Camera source:** *Off*, *Phone camera* or *Simulated*.
  - *Phone camera* opens the camera inside a web view running MediaPipe Pose (Tasks Vision 1.3.0). The image shows all 33 landmarks and the skeleton; the measured leg is highlighted with its knee angle.
  - *Simulated* reads the encoder angle with a 2° bias, 1.5° noise and a 40 ms delay and builds a synthetic side-view body, so the whole screen can be shown without a person.
- **Camera states:** "Asking for the camera", permission refused (with "Open settings"), an error with "Try again", and "No person in view. Step back so hips, knees and ankles are visible."
- **HUD footer:** frame rate, measured leg and its visibility, pose estimation time.
- **Simulation:** a 2D / 3D switch.
  - The whole body follows the camera landmarks; only the knee angles are measured.
  - With "Knees from the encoders" on and the encoders streaming, the knee bend comes from the goniometer.
  - *2D:* a side-view stick figure with a protractor at the measured knee.
  - *3D:* a rigged low-poly character in a three.js web view, legs tinted left and right. Drag to turn, double tap to reset the view.
  - Without the camera, the figures are built from the encoder angles alone.
- **Encoder and camera:** shown when the encoders stream.
  - Encoder angle of the measured leg, camera angle, difference and ankle angle. The difference is the camera minus the encoder at the same instant, latency compensated.
  - *Last 5 seconds:* MAE, RMSE, bias and the share of valid pairs, coloured green under 3°, amber 3–6°, red over 6°.
  - *Session:* number of pairs, bias, 95% limits of agreement, RMSE, peak flexion and the difference at the peak. "Reset" starts the statistics over.
- **Camera options:**
  - Measured leg: Auto (the leg facing the camera), Left, Right.
  - Smoothing: off, light, medium, strong (median filter plus a 2nd-order Butterworth low-pass for the display).
  - Latency compensation in ms (camera samples are paired with the encoder this much earlier).
  - Metrics on: raw angle (true accuracy) or smoothed angle.
  - Phone camera: back or front, lite model (faster) or full model.
  - Knees from the encoders: on or off.

---

## 3. Device

### Objective
Choose the data source, connect to the ESP32, change the encoder settings at run time and watch the link.

### Elements
- **Connection:**
  - Source: *Simulator* (built-in mock ESP32, the default) or *Bluetooth*. Bluetooth is disabled in Expo Go, where the native module is not available.
  - Permissions: Android 12+ asks for `BLUETOOTH_CONNECT` and `BLUETOOTH_SCAN`; older versions ask for location. If permission was refused, the notice offers "Open settings".
  - Bluetooth off: a notice with "Turn on".
  - Devices: the paired devices when the screen opens; "Scan" replaces them with the devices found nearby, with RSSI. `ESP32_GONIOMETER` is tagged "Goniometer" and sorted to the top, then devices by signal strength; paired devices are tagged "Paired".
  - The connect button names what it does ("Connect to the simulator", "Connect to ESP32_GONIOMETER", "Disconnect"). Automatic reconnect makes 5 attempts, 2 s apart, and resumes the stream.
- **Device settings:** stream rate (1–200 Hz), glitch filter (0–10000 ns), brace ratio (0.1–10), counting direction per leg and "Clamp angle to 0–180°".
  - "Apply to device" sends the `R` / `F` / `G` / `D` / `C` line commands (the same as Module 2) and reports what was applied.
  - Values are checked before anything is sent; a comma is accepted as the decimal separator.
  - Nothing is stored on the ESP32: a power cycle returns to the firmware defaults. Changing the glitch filter restarts the counters, so the angle can jump; zero again afterwards.
  - "Defaults" fills in the firmware defaults.
- **Link health:** packet rate, received and lost packets, CRC errors, bytes skipped while resynchronizing, device restarts (timestamp going backwards), the ESP32 time step between packets and the age of the last packet.

---

## 4. History

### Objective
Browse, analyse and export the sessions stored on the phone.

### Elements
- **List:** newest first. Each row shows the date and time, duration, source, subject and task, and the camera RMSE when the camera was on.
- **Empty state:** "No saved sessions", with a hint to record one on the Live tab.
- **Detail:**
  - Angle vs. time for both legs and the camera (dashed). Long sessions are reduced to at most 300 points per line with min-max decimation, so peaks and valleys stay visible.
  - Range table: min, max, mean and ROM per leg, lost packets, and a warning if the recording hit the 1-hour cap.
  - *Encoder and camera:* MAE, RMSE, bias, 95% limits and peak values of the recorded pairs, with a Bland-Altman plot (difference against mean).
  - "Export CSV" shares the file through the share sheet. The columns are the same as the Module 2 desktop export (see the README).
  - "Delete session" removes it after a confirmation.

---

## 5. Settings

### Objective
App preferences, storage and information about the system.

### Elements
- **Connection:** "Connect on launch" and the last used device with its address. "Forget device" clears it and turns auto-connect off. The last data source and device are restored on every launch; auto-connect also connects to that device.
- **Display:** angle unit, Degrees (°) or Radians, for numeric read-outs. Charts and CSV files always use degrees.
- **Storage:** number of saved sessions and their size, with "Delete all sessions" behind a confirmation. Deleting removes the whole sessions folder.
- **About:** app version, device name, link type, packet format (28 bytes, CRC-16), encoder resolution (5000 PPR × 4, 0.018°/count), pose model, project, university and advisor.
- Reconnect timing is not a user setting: 5 attempts, 2 s apart, in `src/config/bluetooth.ts`.
- Settings are stored as `settings.json` in the app's document folder. A missing or corrupt file falls back to the defaults.
