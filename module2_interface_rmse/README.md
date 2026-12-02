# Module 2: Desktop Interface & RMSE Analysis

## Overview

This module provides a responsive PyQt6 desktop application designed to acquire, visualize, and statistically analyze multi-modal joint kinematics in real time. It receives the 50 Hz Bluetooth SPP telemetry stream from the ESP32 hardware, aligns it with optical angles from the computer vision pipeline (Module 3), computes sliding-window RMSE/MAE metrics, visualizes Bland-Altman agreement curves, and exports synchronized CSV sessions.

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
| `src/bluetooth_receiver.py` | Non-blocking background worker thread for Bluetooth SPP stream ingestion |
| `src/analysis_engine.py` | Sliding-window RMSE/MAE and post-hoc Bland-Altman statistical methods |
| `src/csv_logger.py` | Buffered CSV file writer with automatic session timestamping |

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

From the repository root:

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
| Camera (Module 3) | Camera source, measured leg (auto = the leg facing the camera), latency compensation, start / stop |
| Encoder vs camera | Current encoder and camera angle of the camera leg, their difference, **MAE / RMSE / bias over the last 5 s**, valid pair ratio, **session Bland–Altman bias and 95 % limits of agreement**, camera ankle angle |
| Stick figure | Side-view figure: both knees follow the encoders, the camera leg (knee + ankle) is drawn dashed on top. Standing or sitting posture |
| Camera preview | Live annotated camera image (skeleton, knee arc, foot segment and ankle angle) |
| Tabs | Knee angles (encoders + camera), Difference (camera − encoder), Ankle, Encoder counts, Bland–Altman scatter |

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

## TODO Checklist

- [x] Implement sliding-window RMSE / MAE in `analysis_engine.py`
- [x] Implement Bland-Altman bias / SD / limits of agreement in `analysis_engine.py`
- [x] Implement buffered CSV writing and session lifecycle in `csv_logger.py`
- [x] Exclude occluded / `NaN` camera samples from the sliding RMSE and MAE windows (#13)
- [x] Bluetooth SPP receiver thread with stream framing, CRC check and resync (`bluetooth_receiver.py`, `shared/packet_parser.py`)
- [x] Dark-theme UI: connection, Z/S/P commands, live angle and count plots, link health, CSV recording (#10, #11, #12 — encoder part)
- [x] Built-in ESP32 simulator for hardware-free testing
- [x] Camera angle overlay, live 5 s MAE / RMSE / bias panel, session Bland–Altman (camera_worker.py, comparison.py)
- [x] Stick figure driven by encoder knees and camera knee + ankle (stick_figure.py)
- [ ] First run with the real ESP32 and camera together; tune *Latency* (team)
- [ ] Implement Matplotlib Bland-Altman plot export in `analysis_engine.py` (#14)
