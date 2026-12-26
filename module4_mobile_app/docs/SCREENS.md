# Mobile UI Screen Specifications

This document describes the screens of the companion mobile application: what each screen is for, what it shows and how it behaves.

The app has six bottom tabs in this order: **Connect**, **Dashboard**, **Camera**, **Movements**, **History**, **Settings**. It opens on Dashboard. The header on every tab shows the title, a solid connection badge (green connected, orange connecting, reconnecting or "No data" when a streaming board falls silent, red disconnected), the source with the packet rate and loss while streaming, and the recording timer; tapping it opens Connect.

The look is the original one too: #121212 background, #1E1E1E cards with a 1 px border, Arial (Android has none and its licence does not allow us to bundle it: Roboto there), blue (#0077B6) segmented controls and primary buttons, cyan (#00B4D8) outlined buttons and active tab, solid status banners. Left knee cyan, right knee orange, camera lilac.

Three state containers are shared by all screens, so switching tabs never interrupts a stream, the camera or a recording:

- `src/state/TelemetryContext.tsx`: the data source, the connection, zeroing, live metrics, link health, chart series, the session clock, recording and settings.
- `src/state/PeopleContext.tsx`: the persons and which of them is measured.
- `src/state/MotionContext.tsx`: the camera source (phone camera or simulated), the camera pipeline (`src/state/motionPipeline.ts`), the encoder-camera comparison and the pose feed of the 2D and 3D figures.

Hidden tabs stay mounted but are hidden from screen readers.

---

## 1. Connect

### Objective
Choose the data source, connect to the ESP32, change the encoder settings at run time and watch the link.

### Elements
- **Connection:**
  - Source: *Simulator* (built-in mock ESP32, the default) or *Bluetooth*. Bluetooth is disabled in the browser version, where the native module is not available.
  - Permissions: Android 12+ asks for `BLUETOOTH_CONNECT` and `BLUETOOTH_SCAN`; older versions ask for location. If permission was refused, the notice offers "Open settings".
  - Bluetooth off: a notice with "Turn on".
  - Devices: the paired devices when the screen opens; "Scan" replaces them with the devices found nearby, with RSSI. `ESP32_GONIOMETER` is tagged "Goniometer" and sorted to the top, then devices by signal strength; paired devices are tagged "Paired".
  - The connect button names what it does ("Connect to the simulator", "Connect to ESP32_GONIOMETER", "Disconnect"). Automatic reconnect makes 5 attempts, 2 s apart, and resumes the stream.
  - A recording waits while the app reconnects and goes on afterwards; when the connection ends, it is saved. A notice here and on the Dashboard says so. The source and the device cannot be changed during a recording.
- **Device settings:** stream rate (1–200 Hz), glitch filter (0–10000 ns), brace ratio (0.1–10), counting direction per leg and "Clamp angle to 0–180°".
  - "Apply to device" sends the `R` / `F` / `G` / `D` / `C` line commands (the same as Module 2) and reports what was applied.
  - Values are checked before anything is sent; a comma is accepted as the decimal separator.
  - Nothing is stored on the ESP32: a power cycle returns to the firmware defaults. The app therefore sends the saved settings after every new connection. New settings clear the zero; set it again afterwards. During a recording or while the zero is set they cannot be changed.
  - "Defaults" fills in the firmware defaults.
- **Link health:** packet rate, received and lost packets, CRC errors, bytes skipped while resynchronizing, device restarts (timestamp going backwards), the ESP32 time step between packets and the age of the last packet.

---

## 2. Dashboard

### Objective
The measurement screen: both knee angles at a glance, with the commands needed to run a session.

### Elements
- **Notices:** "Not connected." with a Connect button (opens the Connect tab), "Connection lost. Reconnecting.", "Stream paused. Press Start to see the angles, or Record to save them.", and what became of the zero.
- **Angle read-outs:** left and right knee as plain numbers with the range since the start below them, one decimal in degrees or three in radians, following Settings. A dash means that nothing is measured. The transmitted value is shown as it is, so a negative value means hyperextension or a direction setting that needs flipping on the Connect tab.
- **Zero:** "not set since connecting" or "set 14:05".
- **Figure:** the 2D figure driven by the encoders (or by the camera body when the camera is on). Both knee angles are repeated in a strip under the ground line. The switch *Side | Front* at the top right says from where the figure is seen; it is the same setting as on the Camera tab. From the side each knee carries a protractor, and with the simulator a shank can be dragged to bend that knee; double tap or "Release" hands it back to the encoder. From the front the knee bends towards the viewer, so there is no protractor and nothing to drag.
- **Charts:** a 10-second live chart with six views, named and coloured as in the desktop program: *Angles* (both encoders and the camera, dashed), *Difference* (camera minus encoder), *Ankle*, *Counts*, *Speed* and *Bland-Altman*. "Large" shows one of them over the whole screen.
- **Range of motion:** min, max and ROM per leg, with "Reset".
- **Target angle:** a target from 10° to 150° in 10° steps per leg. Each time the knee passes the target and comes back, the repetition count goes up and the phone vibrates. "Reset count" clears it.
- **Recording:** the person (opens *People*), the task and the sample count. The file name uses the code of the person and the task, never the name.
- **Command dock:**
  - *Zero (Z)*: the app waits until both knees keep still, only then sends the command, and checks that both read 0. "Cancel zero" ends the waiting. Curves, ranges and camera pairs from before the new zero are thrown away. It is disabled during a recording.
  - *Start (S)* / *Pause (P)*: the stream only.
  - *Record (R)* / *Stop, save*: starts the stream if needed; stopping saves the recording to History and lets the stream run on.
  - The screen stays on during a recording. If the app goes to the background, the recording is ended and saved.
  - Pause keeps the last angles. When the board falls silent or the connection is gone, the read-outs show a dash instead of old angles; the ranges stay.
  - An empty chart says what is missing: the connection, Start or the camera.

### People
Opened from the row "Person": search, choose, "Nobody" (anonymous), new, edit, delete. A person has a code (part of the file names) and, if wanted, a name, the affected knee, sex, year of birth, body measures and notes. Deleting a person keeps the recordings.

---

## 3. Camera

### Objective
Measure the knee with the phone camera, compare it with the encoders and show the movement as a 2D or 3D figure, as the Module 2 desktop app does. The phone uses one camera.

### Elements
- **Camera guide:** a dialog with drawings: where the camera has to stand, light, clothes, and what to calibrate.
- **Camera source:** *Off*, *Phone camera* or *Simulated*.
  - *Phone camera* opens the camera inside a web view running MediaPipe Pose (Tasks Vision 1.3.0). The image shows all 33 landmarks and the skeleton; the measured leg is highlighted with its knee angle.
  - *Simulated* reads the encoder angle with a 2° bias, 1.5° noise and a 40 ms delay and builds a synthetic side-view body, so the whole screen can be shown without a person.
- **Camera HUD:** the knee angle tag sits in front of the knee in a dark box, kept inside the picture.
- **Camera states:** "Asking for the camera", permission refused (with "Open settings"), an error with "Try again", and "No person in view. Step back so hips, knees and ankles are visible."
- **HUD footer:** frame rate, measured leg and its visibility, pose estimation time.
- **Figure:** two switches, *2D | 3D* and *Side | Front*, which are kept in the settings, and *Standing | Sitting* for the pose while nobody is seen.
  - The whole body follows the camera landmarks; only the knee angles are measured. If the camera stands at the side, the widths in the front view are only estimated.
  - With "Knees from the encoders" on and the encoders streaming, the knee bend comes from the goniometer. The leg measured by the camera is then drawn beside it.
  - *2D:* a line figure with all landmarks, as on the Dashboard.
  - *3D:* the character of the desktop program with its muscles, drawn in a web view. From the side each knee shows an arc and its angle, from the front only the angle. Pinch to zoom to the knees, double tap to see the whole person again.
  - Without the camera, the figures are built from the encoder angles alone; without both they rest calmly.
- **Encoder and camera:** shown when the encoders stream.
  - Encoder angle of the measured leg, camera angle, difference and ankle angle. The difference is the camera minus the encoder at the same instant, latency compensated.
  - *Last 5 seconds:* MAE, RMSE, bias and the share of valid pairs, coloured green under 3°, amber 3–6°, red over 6°.
  - *Session:* number of pairs, bias, 95% limits of agreement, RMSE, peak flexion and the difference at the peak. "Reset" starts the statistics over.
- **While recording** the camera source, the options that change values and "Reset" are locked: a file has one camera and one set of values. A camera that sends no pictures for a second says so, and its angles disappear.
- **Camera options:**
  - Measured leg: Auto (the leg facing the camera), Left, Right.
  - Smoothing: off, light, medium, strong (median filter plus a 2nd-order Butterworth low-pass for the display).
  - Latency compensation in ms (camera samples are paired with the encoder this much earlier).
  - Metrics on: raw angle (true accuracy) or smoothed angle.
  - Phone camera: back or front, lite model (faster) or full model.
  - Knees from the encoders: on or off.

---

## 4. Movements

### Objective
Show a movement, let the user copy it and give points, as the desktop program does.

### Elements
- **Library:** the built-in example and the saved movements, each with a small picture and its facts. *Record new* records one, *Open file* reads a `.kgmove` file.
- **Movement:** a mini 3D figure does the movement (pause, half speed); buttons to try, edit, share and delete it.
- **Try it:** a countdown, the figure to copy beside the person, the points out of 10 while moving, and a result with what to improve. Needs the encoders; the camera adds the body.
- **Record:** the movement is recorded from the encoders and the camera, cut to one clean repetition, shown, and saved with a name, a description, and repetitions or a holding time.

---

## 5. History

### Objective
Browse, analyse and export the sessions stored on the phone.

### Elements
- **List:** newest first, every recording, also those without a person. If a person is chosen, a filter shows only theirs.
- **Progress:** the range or the peak angle of both legs over the recordings of the chosen person.
- **Empty state:** "No saved sessions", with a hint to record one on the Dashboard tab.
- **Detail:**
  - Angle vs. time for both legs and the camera (dashed). Long sessions are reduced to at most 300 points per line with min-max decimation, so peaks and valleys stay visible.
  - Range table: min, max, mean and ROM per leg, lost packets, and a warning if the recording hit the 1-hour cap.
  - *Encoder and camera:* MAE, RMSE, bias, 95% limits and peak values of the recorded pairs, with a Bland-Altman plot (difference against mean).
  - *Export:* Excel (data, results and charts), text (report) or CSV (the recording as it is), through the share sheet, in the browser as a download. "Write the name of the person into the report" is shown if there is a name.
  - "Delete session" removes it after a confirmation.

---

## 6. Settings

### Objective
App preferences, storage and information about the system.

### Elements
- **Connection:** "Connect on launch" and the last used device with its address. "Forget device" clears it and turns auto-connect off. The last data source and device are restored on every launch; auto-connect also connects to that device.
- **Display:** angle unit, Degrees (°) or Radians, for numeric read-outs. Charts and CSV files always use degrees.
- **Storage:** number of saved sessions and their size, with "Delete all sessions" behind a confirmation. Deleting removes the whole sessions folder.
- **About:** app version, device name, link type, packet format (28 bytes, CRC-16), encoder resolution (5000 PPR × 4, 0.018°/count), pose model, project, university and advisor.
- Reconnect timing is not a user setting: 5 attempts, 2 s apart, in `src/config/bluetooth.ts`.
- Settings are stored as `settings.json` in the app's document folder. A missing or corrupt file falls back to the defaults.
