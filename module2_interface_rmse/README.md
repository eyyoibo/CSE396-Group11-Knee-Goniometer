# Module 2: Desktop Interface & RMSE Analysis

## Overview

This module provides a responsive PyQt6 desktop application designed to acquire, visualize, and statistically analyze multi-modal joint kinematics in real time. It receives the ESP32 Bluetooth SPP telemetry stream (50 Hz by default), aligns it with optical angles from the computer vision pipeline (Module 3), computes sliding-window RMSE/MAE metrics, visualizes Bland-Altman agreement curves, and exports synchronized CSV sessions.

## Core Features

- **Bluetooth SPP Acquisition:** Dedicated `QThread` serial worker that continuously receives 28-byte binary packets, validates CRC-16 checksums, and handles connection recovery.
- **High-Performance Plotting:** Utilizes `pyqtgraph` for hardware-accelerated 30–50 FPS rendering of dual angular waveforms ($\theta_{enc}$ vs $\theta_{cam}$), raw pulse counts $N(t)$, and derivative velocities $\Delta N(t)$.
- **Sliding-Window Discrepancy Engine:** Computes real-time Root Mean Square Error (RMSE) and Mean Absolute Error (MAE) over a 5-second circular buffer.
- **Bland-Altman Agreement Plot:** Calculates systematic bias ($\bar{d}$), standard deviation of differences ($SD$), and $95\%$ Limits of Agreement ($\bar{d} \pm 1.96 \cdot SD$).
- **Synchronized CSV Logging:** Writes time-aligned multi-channel session files with microsecond timestamps and validity flags.

## Architecture

```text
┌─────────────────────────────────────────┐
│              MainWindow                 │
│  ┌──────────┐  ┌──────────────────┐     │
│  │ Controls │  │ PyQtGraph        │     │
│  │ (Z/S/P)  │  │ Live Charts      │     │
│  └──────────┘  └──────────────────┘     │
│       │              ▲                  │
│       ▼              │                  │
│  ┌──────────────────────────────────┐   │
│  │   BluetoothReceiver (QThread)    │   │
│  │   Packet parsing & CRC-16 check  │   │
│  └──────────────────────────────────┘   │
│       │                                 │
│       ▼                                 │
│  ┌────────────────┐  ┌──────────────┐   │
│  │ AnalysisEngine │  │  CSVLogger   │   │
│  │ RMSE, MAE,     │  │  Disk I/O    │   │
│  │ Bland-Altman   │  │              │   │
│  └────────────────┘  └──────────────┘   │
└─────────────────────────────────────────┘
```

## Source Code Layout

| File | Responsibility |
|---|---|
| `src/main_window.py` | PyQt6 main UI window, layout, and control signal/slot bindings |
| `src/bluetooth_receiver.py` | Non-blocking background worker thread for Bluetooth SPP stream ingestion, plus the in-process ESP32 simulator |
| `src/analysis_engine.py` | Sliding-window RMSE/MAE and post-hoc Bland-Altman statistical methods |
| `src/comparison.py` | Encoder history on the PC clock, camera-to-encoder pairing and interpolation, window and session statistics |
| `src/camera_worker.py` | Module 3's pose stream in a `QThread` (`CameraWorker`) and background camera discovery (`CameraScanner`) |
| `src/figure_panel.py` | The figure area: a segmented **2D \| 3D** switch (2D is the default) over the two views; only the visible view is fed, the hidden one catches up when shown |
| `src/stick_figure_2d.py` | 2D side-view stick figure with the dashed camera leg; drag the leg in simulator mode (pure leg geometry is unit-tested) |
| `src/body_motion.py` | Qt-free camera-to-skeleton conversion for the 3D character: world landmarks in one body frame, visibility hysteresis 0.5 / 0.3, One Euro smoothing, 1 s hold then ease to the rest pose, root and ground, encoder knee override (hinge, 0–160°) |
| `src/figure_web_view.py` | The 3D view: the mobile app's rigged character in a `QWebEngineView` (offline). Sends the page one throttled JSON call per update; "Knees from the encoders" (default on) with the camera leg drawn dashed; drag = orbit, wheel = zoom, three-quarter default view |
| `assets/sim3d/` | The page itself: `src/*.ts` (port of the mobile app's `sim3d.ts` and `retarget.ts`), `lowpolyboy.glb`, and the built `sim3d.bundle.js` (three.js + model, committed; rebuild with `npm install && node build.js` only after changing `src/`) |
| `src/figure3d.py` | Pure 3D geometry behind the stick figure: leg maths, orbit camera, perspective projection, leg dragging on the screen, `Pose` (segment directions) |
| `src/pose_retarget.py` | Turns the 33 camera landmarks into a `Pose` for the figure (fixed body size, visibility check, smoothing) and makes fake landmarks for the simulated camera |
| `src/link_stats.py` | Packet rate, loss, CRC errors, device restarts and timestamp spacing |
| `src/csv_logger.py` | Buffered CSV file writer with automatic session timestamping |

The calculations of `analysis_engine.py`, `comparison.py`, `link_stats.py`,
`csv_logger.py`, `body_motion.py`, `figure3d.py` and `pose_retarget.py` are done by the C
library libkg ([`../core/`](../core/)); `src/kg_types.py` has the C types they share. Run
`run\build_native.bat` first.

## Mathematical Formulations

### Sliding-Window Root Mean Square Error (RMSE)
$$\text{RMSE} = \sqrt{\frac{1}{N}\sum_{i=1}^{N} \left(\theta_{camera}(t_i) - \theta_{encoder}(t_i)\right)^2}$$

### Sliding-Window Mean Absolute Error (MAE)
$$\text{MAE} = \frac{1}{N}\sum_{i=1}^{N} |\theta_{camera}(t_i) - \theta_{encoder}(t_i)|$$

### Bland-Altman Analysis
* **Pairwise Differences:** $D_i = \theta_{camera}(t_i) - \theta_{encoder}(t_i)$
* **Mean Difference (Bias):** $\bar{d} = \frac{1}{N}\sum_{i=1}^{N} D_i$
* **Limits of Agreement (LoA):** $\bar{d} \pm 1.96 \cdot SD(D)$

## Installation & Launch

On Windows, the scripts in [`../run/`](../run/) do all of this:

```bat
run\setup.bat             :: once per computer: .venv + packages + pose model
run\module2_desktop.bat   :: start this module
run\test_module2.bat      :: this module's own test suite
```

Manually, from the repository root:

```bash
pip install -r module2_interface_rmse/requirements.txt
pip install -r module3_mediapipe_simulation/requirements.txt   # for the camera
python scripts/download_pose_model.py                           # once
python -m module2_interface_rmse.src.main_window
```

The window combines both measurement chains:

| Area | What it shows |
|---|---|
| Connection / Device commands / Live values / Link health | Encoder side (Module 1): port, Z / S / P, both knee angles and counts, packet rate, loss, CRC errors, restarts, timing |
| Device settings (Module 1) | Changes the firmware's encoder settings live: stream rate, PCNT glitch filter, brace ratio, per-encoder direction, angle clamping |
| Camera (Module 3) | Camera source, measured leg (auto = the leg facing the camera), latency compensation, start / stop |
| Encoder vs camera | Current encoder and camera angle of the camera leg, their difference, **MAE / RMSE / bias over the last 5 s** (green < 3°, amber 3–6°, red > 6°), valid pair ratio, **session Bland–Altman bias and 95 % limits of agreement**, **peak discrepancy at maximum flexion**, camera ankle angle |
| Stick figure | Switch **2D \| 3D** above the figure (2D by default; the choice is kept while the program runs and never interrupts the serial link, the camera, the recording or the RMSE). 2D: side-view figure: both knees follow the encoders, the camera leg (knee + ankle) is drawn dashed on top. Standing or sitting posture |
| Camera preview | Live annotated camera image (skeleton, knee arc, foot segment and ankle angle) |
| Tabs | Knee angles (encoders + camera), Difference (camera − encoder), Ankle, Encoder counts, Velocity (dN per sample), Bland–Altman scatter with PNG export |

Hardware-free try-out: pick **"Simulator (no hardware)"** as the port and
**"Simulated (encoder + noise)"** as the camera source. The simulated camera
copies the left encoder with a 2° bias, 1.5° noise and 40 ms delay, so the
panel should show a bias near +2° once *Latency* is set to 40 ms.

### Keyboard shortcuts

`S` start · `P` pause · `Z` zero · `C` camera on/off · `R` recording on/off ·
`Esc` stop camera. They do nothing while a text field (Subject / Task) has the
cursor.

### Camera smoothing

*Smoothing* sets the display filter: a running median removes single-frame
MediaPipe jumps, then a low-pass filter calms the jitter (Off / Light 6 Hz /
Medium 3 Hz / Strong 1.5 Hz; default Medium). In *Auto* leg mode the measured
leg only changes after the other leg has been clearly more visible for 15
frames in a row. *Metrics on* chooses whether MAE / RMSE use the raw camera
angle (true camera accuracy) or the smoothed one (less noise, but delayed:
raise *Latency* by about 100 ms).

### How the two signals are paired

* Encoder packets carry the ESP32 timestamp; they are mapped onto the PC
  clock using the fastest-arriving packets, which removes Bluetooth jitter
  (`comparison.EncoderHistory`).
* Each camera frame is timestamped when it is read (before pose estimation)
  and queued until the encoder data covers that moment, then paired with the
  encoder angle linearly interpolated between the two neighbouring packets
  (`comparison.CameraPairer`).
* *Latency* shifts camera samples earlier to compensate for the camera's own
  delay; set it to the value that gives the lowest RMSE during a smooth
  movement (typically 30–80 ms for a USB webcam).
* Metrics use the **raw** camera angle (the causal display filter would add
  delay). Final results should still be computed offline from the CSV.

### Connecting to the ESP32 (Windows)

1. Power the ESP32, open *Settings → Bluetooth & devices → Add device* and pair
   `ESP32_GONIOMETER`.
2. Windows creates two COM ports for it. *More Bluetooth settings → COM Ports*
   shows which one is **Outgoing** — select that one in the app.
3. Click **Connect** (opening a Bluetooth port can take ~10 s). With
   "Send S after connecting" ticked, streaming starts automatically.

### Module 1 bench test checklist

| # | Test | Pass criterion |
|---|---|---|
| 1 | Connect, stream for 1 min | Packet rate ≈ 50 Hz, lost 0, CRC errors 0, device Δt ≈ 20 ms |
| 2 | Turn each encoder shaft slowly both ways | Counts go up / down smoothly, no jumps; left and right respond independently |
| 3 | Mark the shaft, turn exactly one full turn | Counts change by 20 000 (5000 PPR × 4) and the angle by 360° (× ratio in `config.h`) |
| 4 | Press **Zero [Z]** | Both angles jump to 0.00° at the current position |
| 5 | Bend the knee (brace on) | Angle increases on **both** sides; if one goes negative flip `*_ENCODER_DIRECTION` in `config.h` |
| 6 | Return to the zeroed position after 20 bends | Angle back within ±0.1° (no lost counts) |
| 7 | **Pause [P]**, then **Start [S]** | Rate drops to 0, then back to 50 Hz; a gap appears in the plot |
| 8 | Walk 3 m away with the ESP32 | Loss < 1 %, no disconnect |
| 9 | 10-minute run on battery, recording on | No restarts, loss < 1 %; CSV row count ≈ 30 000 |

Recordings are written to `recordings/session_<date>_<subject>_<task>.csv`,
one row per encoder packet. Camera columns (`camera_side`, `camera_angle`,
`camera_ankle`, `visibility`) hold the latest camera sample if it is at most
50 ms old; `valid_flag` is 1 when that camera knee angle is valid.

### Device settings (what used to need a reflash)

The panel on the left sends the five settings commands of
`shared/device_commands.py` to the running firmware, so the values that used
to be `#define`s in `module1_hardware_encoder/include/config.h` can be tried
on the bench without rebuilding and reflashing:

| Field | Command | Setting | Range |
|---|---|---|---|
| Stream rate | `R<hz>` | Packets per second (`TX_FREQ_HZ`) | 1–200 Hz, default 50 |
| Glitch filter | `F<ns>` | PCNT pulse width rejected as noise; 0 = off | 0–10000 ns, default 1000 |
| Brace ratio | `G<ratio>` | Knee angle per encoder shaft angle: 1.0 hinge, 2.0 geared | 0.1–10.0 |
| Direction L / R | `D<l>,<r>` | Counting direction of each mirror-mounted encoder | ±1 |
| Clamp | `C<0\|1>` | Limit the transmitted angle to 0–180° | off by default |

**Apply to device** sends all five, the rate last, and reports what was
applied in the panel and the status bar. Values outside the ranges above are
refused before anything is written to the link, by the same limits the
firmware enforces.

Two things to know:

* Nothing is stored on the ESP32. A power cycle returns to the `config.h`
  defaults, so the values that prove correct on the bench should be written
  back into that file.
* Changing the glitch filter stops and restarts the counter units, which can
  shift the raw count. Press **Zero [Z]** afterwards.

The built-in simulator obeys the same commands (the glitch filter has no
effect there, as there is no pulse train), so the panel can be demonstrated
and is unit-tested without an ESP32:
`tests/module2_interface_rmse/test_simulated_link.py`.

### Choosing a camera

OpenCV cannot list capture devices by name, and on Windows an index can
report itself as "open" while never delivering a frame — a virtual camera, or
a device another application is holding. The **Source** row therefore shows
only the indices that actually returned a frame, with the resolution and FPS
the driver reported, found by probing indices 0–5 in a background thread
(`camera_worker.CameraScanner` → `camera_capture.list_cameras`).

* The scan runs once at start-up; **Rescan** repeats it after plugging a
  camera in or closing the application that held it.
* While a camera is running, Rescan is disabled: probing a device in use
  would fail.
* If nothing is found, the plain indices stay selectable by hand and the
  simulated source always works.

## TODO Checklist

- [x] Implement sliding-window RMSE / MAE in `analysis_engine.py`
- [x] Implement Bland-Altman bias / SD / limits of agreement in `analysis_engine.py`
- [x] Implement buffered CSV writing and session lifecycle in `csv_logger.py`
- [x] Exclude occluded / `NaN` camera samples from the sliding RMSE and MAE windows (#13)
- [x] Bluetooth SPP receiver thread with stream framing, CRC check and resync (`bluetooth_receiver.py`, `shared/packet_parser.py`)
- [x] Dark-theme UI: connection, Z/S/P commands, live angle and count plots, link health, CSV recording (#10, #11, #12 — encoder part)
- [x] Built-in ESP32 simulator for hardware-free testing
- [x] Camera angle overlay, live 5 s MAE / RMSE / bias panel, session Bland–Altman (camera_worker.py, comparison.py)
- [x] 3D character (the mobile app's rig) driven by the encoders and the camera; drag to orbit, wheel to zoom (figure_web_view.py, assets/sim3d)
- [x] While the camera runs, the 3D figure copies the whole pose seen by the camera (pose_retarget.py)
- [x] Live device settings panel: stream rate, glitch filter, brace ratio, direction and clamping over the R / F / G / D / C commands (`shared/device_commands.py`)
- [x] Camera discovery that lists only the indices which really deliver frames (`camera_worker.CameraScanner`)
- [ ] First run with the real ESP32 and camera together; tune *Latency* (needs bench validation and a real camera)
- [x] Matplotlib Bland–Altman PNG export with annotated bias and limits of agreement (`analysis_engine.export_bland_altman_plot`, #14)
- [x] Peak angle discrepancy at maximum flexion (`analysis_engine.compute_peak_discrepancy`)
- [x] Inter-sample count delta dN(t) plot, the angular velocity indicator of issue_07
- [x] Status-bar indicators: link state, packet rate, elapsed session time, recording state (issue_05)
- [ ] Repeated-measures Bland–Altman adjustment across subjects (not implemented; needs the recorded sessions, issue_09)
