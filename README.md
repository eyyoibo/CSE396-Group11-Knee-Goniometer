# Dual-Encoder Wireless Knee Goniometer & Markerless Single-Camera Pose Estimation Comparison System

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Python 3.10+](https://img.shields.io/badge/Python-3.10%2B-green.svg)](https://www.python.org/)
[![ESP32 Hardware](https://img.shields.io/badge/Hardware-ESP32%20PCNT-orange.svg)](https://docs.espressif.com/)
[![MediaPipe Pose](https://img.shields.io/badge/Vision-MediaPipe%20Pose-red.svg)](https://ai.google.dev/edge/mediapipe/solutions/vision/pose_landmarker)
[![CI Pipeline](https://github.com/eyyoibo/CSE396-Group11-Knee-Goniometer/actions/workflows/ci.yml/badge.svg)](https://github.com/eyyoibo/CSE396-Group11-Knee-Goniometer/actions/workflows/ci.yml)

---

## 📌 Project Overview

This repository hosts a multi-modal biomechanical joint kinematics measurement platform that performs real-time cross-validation between:
1. **A Wearable Dual-Encoder Wireless Goniometer:** An untethered,
   battery-powered ESP32 system reading two 5000 PPR incremental rotary
   encoders via hardware pulse counters (PCNT) and streaming telemetry at a
   default $50\text{ Hz}$ over Bluetooth Serial (SPP).
2. **A Markerless Optical Pose Estimation Pipeline:** A monocular 720p (1280x720) @ 30 FPS RGB camera tracking lower-limb landmarks using Google MediaPipe Pose (BlazePose) and calculating knee flexion/extension angles via 2D vector kinematics.
3. **A Real-Time Desktop Dashboard & Analytics Engine:** Synchronizes both data streams, computes sliding-window RMSE/MAE metrics, visualizes 2D schematic kinematics, plots live angle curves, and logs standardized CSV data.
4. **A Companion Mobile Application:** Provides remote wireless monitoring, calibration controls, and field assessment capabilities.

> [!NOTE]
> **Engineering Disclaimer:** This system is an exploratory technical validation prototype and engineering evaluation benchmark. It is not intended as a certified clinical diagnostic or therapeutic medical device.

---

## 👥 Project Team (Group 11)

Advisor: Prof. Dr. Erkan Zergeroğlu

| Name | Role / Assigned Focus |
|:---|:---|
| **İbrahim Halil Doğan** | Sensor Hardware & Power Interface, Embedded Firmware (ESP32 PCNT, Bluetooth SPP), Integration, CI/CD & Testing, Mobile App |
| **Mert Canoğlu** | Sensor Hardware & Power Interface (encoders, AM26LV32 receiver, battery & power chain), Embedded Firmware & Kinematic Transform |
| **Cem Baygın** | Optical Kinematics & Vector Processing, Desktop GUI Dashboard & Real-Time Plotter (PyQt6), Mobile App |
| **Cansu Bulut** | Computer Vision Landmark Detection (MediaPipe), Optical Kinematics & Vector Processing, Integration, CI/CD & Testing |
| **Mertalp Ovalı** | Computer Vision Landmark Detection (MediaPipe), Desktop GUI Dashboard & Real-Time Plotter (PyQt6) |

Assignments follow the six modules of the submitted project proposal. Their
mapping onto the folders of this repository:

| Repository folder | Proposal module(s) | Owners |
|:---|:---|:---|
| `module1_hardware_encoder/` | 1. Sensor Hardware & Power Interface · 2. Embedded Firmware & Kinematic Transform | İbrahim Halil Doğan, Mert Canoğlu |
| `module2_interface_rmse/` | 5. GUI Dashboard & Real-Time Plotter | Cem Baygın, Mertalp Ovalı |
| `module3_mediapipe_simulation/` | 3. Computer Vision Landmark Detection · 4. Optical Kinematics & Vector Processing | Mertalp Ovalı, Cansu Bulut, Cem Baygın |
| `shared/`, `tests/`, CI | 6. Integration, CI/CD & Testing | İbrahim Halil Doğan, Cansu Bulut |
| `module4_mobile_app/` | Extension beyond the proposal | İbrahim Halil Doğan, Cem Baygın |

---

## 🔬 Research Scope & Hypotheses

* **Primary Research Question:** How do knee flexion-extension angles estimated from single-camera 2D markerless pose estimation compare quantitatively against high-resolution mechanical dual-encoder measurements during functional movements (squat, sit-to-stand, and linear gait)?
* **Hypothesis 1 (H1):** In tasks where the sagittal plane orientation remains perpendicular to the optical axis without limb occlusion (squat and sit-to-stand), the discrepancy (MAE/RMSE) between camera and encoder angle series will be significantly lower than in gait trials where self-occlusion occurs.
* **Hypothesis 2 (H2):** Landmark visibility scores ($v < 0.6$) and invalid frame ratios reported by MediaPipe will exhibit a strong positive correlation (Spearman rank correlation $r_s$) with instantaneous absolute angle discrepancy ($|\theta_{cam} - \theta_{enc}|$).

---

## 🏗️ System Architecture

```mermaid
flowchart TD
    subgraph M1["MODULE 1: Hardware & Encoder Signal Processing"]
        E1["Left Knee Encoder (5000 PPR)"] -->|Diff Signal| DR["Differential Line Receiver (AM26LV32)"]
        E2["Right Knee Encoder (5000 PPR)"] -->|Diff Signal| DR
        DR -->|3.3V Logic| ESP["ESP32 Microcontroller (PCNT 4x Hardware Counter)"]
        ESP -->|Angle Math & Framing| BT["Bluetooth Classic SPP Stream (50 Hz default)"]
    end

    subgraph M3["MODULE 3: Simulation & MediaPipe Pose Estimation"]
        CAM["720p @ 30 FPS RGB Camera"] --> OCV["OpenCV Video Capture"]
        OCV --> MP["MediaPipe Pose Landmark Detector"]
        MP --> ANG["2D Vector Angle Calculator & Butterworth Filter"]
        ANG --> SIM["2D Schematic Leg Kinematic Overlay"]
    end

    subgraph M2["MODULE 2: Desktop Interface & RMSE Analysis"]
        BT -->|28-byte Telemetry Stream| GUI["PyQt6 / PyQtGraph Desktop Dashboard"]
        ANG -->|Time-Aligned Optical Angle| GUI
        GUI --> STATS["Live Analysis: Sliding 5s Window RMSE & MAE"]
        STATS --> BA["Bland-Altman Agreement Analyzer"]
        GUI --> CSV["Synchronized CSV Session Logger"]
    end

    subgraph M4["MODULE 4: Mobile Application (Field / Portable Testing)"]
        BT -.->|Wireless Stream| MOB["React Native / Expo Mobile App"]
        MOB --> M_DASH["Live Angular Gauge & Waveform Display"]
        MOB --> M_CTRL["Remote Z/S/P Calibration & Control"]
    end
```

---

## 📁 Repository Directory Structure

```text
CSE396-Group11-Knee-Goniometer/
├── .github/
│   ├── ISSUE_TEMPLATE/        # Standardized issue templates (bug, feature, task)
│   ├── workflows/             # GitHub Actions CI workflow (flake8, pytest)
│   ├── copilot-instructions.md # AI agent & contributor code standards
│   └── pull_request_template.md # Pull request review checklist
│
├── module1_hardware_encoder/  # MODULE 1: ESP32 Firmware & Signal Hardware
│   ├── README.md              # Hardware specs, 4x PCNT decoding, controls and settings protocol
│   ├── platformio.ini         # PlatformIO ESP-IDF build configuration
│   ├── sdkconfig.defaults     # ESP-IDF Kconfig defaults (Bluetooth Classic + SPP)
│   ├── include/               # config.h (pin map), telemetry_packet.h, packet_core.h
│   ├── src/                   # main.c (PCNT/SPP/FreeRTOS), packet_core.c, CMakeLists.txt
│   └── docs/
│       ├── WIRING.md          # AM26LV32 pinout & ESP32 GPIO assignments
│       └── BREADBOARD_ASSEMBLY.md # Step-by-step breadboard build order
│
├── module2_interface_rmse/    # MODULE 2: Desktop GUI & Statistical Discrepancy Engine
│   ├── README.md              # PyQt6 GUI architecture, MAE/RMSE/Bland-Altman math
│   ├── requirements.txt       # Python dependencies (PyQt6, pyqtgraph, pyserial, etc.)
│   └── src/                   # GUI, receiver QThread + ESP32 simulator, statistics,
│                              # camera worker, comparison, stick figure, CSV logger
│
├── module3_mediapipe_simulation/ # MODULE 3: Optical Pose Pipeline & 2D Kinematics
│   ├── README.md              # MediaPipe pipeline, vector angle formulations
│   ├── requirements.txt       # Vision dependencies (OpenCV, MediaPipe, SciPy)
│   └── src/                   # Capture & camera discovery, landmark detection,
│                              # angle calculator, overlay renderer, live pipeline
│
├── module4_mobile_app/        # MODULE 4: Cross-Platform Mobile Application
│   ├── README.md              # React Native / Expo architecture & field testing
│   ├── package.json           # Mobile dependencies
│   ├── app.json               # Expo app configuration and permissions
│   ├── docs/SCREENS.md        # UI/UX specifications for 5 primary app screens
│   ├── plugins/__tests__/     # Expo plugin Jest tests
│   └── src/                   # Screens, gauges, Bluetooth service
│       ├── components/__tests__/
│       ├── data/__tests__/
│       ├── protocol/__tests__/
│       ├── recording/__tests__/
│       ├── screens/__tests__/
│       ├── services/__tests__/
│       ├── settings/__tests__/
│       ├── state/__tests__/
│       ├── storage/__tests__/
│       ├── telemetry/__tests__/
│       └── utils/__tests__/   # Jest tests co-located with the source they test
│
├── shared/                    # Shared Cross-Module Utilities
│   ├── packet_parser.py       # Binary 28-byte packet unpacker and CRC-16 validator
│   ├── device_commands.py     # Host-to-firmware command codec (Z/S/P + R/F/G/D/C)
│   └── synthetic_data_generator.py # Hardware-free 28-byte stream generator
│
├── run/                       # Launch & test scripts, one per module (Windows .bat)
│   ├── README.md              # Script usage and test-suite details
│   ├── _common.bat            # Shared interpreter and path setup
│   ├── setup.bat              # One-time: .venv, module packages, pose model
│   ├── module1_monitor.bat    # M1 serial console (PlatformIO or pyserial)
│   ├── module1_build.bat      # M1 firmware build / upload (PlatformIO)
│   ├── module2_desktop.bat    # M2 desktop application
│   ├── module3_camera.bat     # M3 standalone camera application
│   ├── module4_mobile.bat     # M4 Expo development server
│   ├── test_module1.bat       # Module 1 host C tests
│   ├── test_module2.bat       # Module 2 pytest suite
│   ├── test_module3.bat       # Module 3 pytest suite
│   ├── test_module4.bat       # Module 4 Jest suite
│   ├── test_all.bat           # Every suite + summary table
│   └── demo_all.bat           # Every module at once, each in its own window
│
├── tests/                     # Host C and Python automated test suites
│   ├── module1_hardware_encoder/ # C tests for packet_core.c, compiled with gcc
│   ├── module2_interface_rmse/   # RMSE/MAE/Bland-Altman, pairing, simulator
│   ├── module3_mediapipe_simulation/ # Angle maths, filters, pose pipeline
│   ├── shared/                   # Packet framing, CRC, generator, commands
│   └── scripts/                  # Static-hold analysis CLI
│
├── docs/                      # Technical Documentation & Protocols
│   ├── experiment_protocol.md # 15-participant experimental & ethical protocol
│   └── issues/                # 16 pre-written Markdown issue files
│
├── scripts/
│   ├── download_pose_model.py # Downloads the MediaPipe Pose Landmarker model
│   ├── serial_monitor.py      # M1 serial console without PlatformIO (pyserial)
│   ├── analyze_static_holds.py# Static-hold accuracy report from a session CSV
│   ├── create_github_issues.py# CLI tool to push docs/issues/ to the GitHub API
│   └── update_remote_issues.py# CLI tool to sync edits back to existing issues
│
├── ARCHITECTURE.md            # Comprehensive system architecture & data contract
├── CONTRIBUTING.md            # Git branching, commit conventions, and PR workflow
├── AGENTS.md                  # Autonomous agent & contributor operational guide
├── LICENSE                    # MIT License
├── pyproject.toml             # Pytest configuration (testpaths, pythonpath)
└── requirements.txt           # Shared root dependencies (vision, numpy, test tooling)
```

> Module-specific Python dependencies live in each module's own
> `requirements.txt` — the root file only covers what is shared.

---

## 📡 Telemetry Protocol Specification

The ESP32 firmware streams fixed 28-byte binary packets at a default rate of
$50\text{ Hz}$ over Bluetooth SPP:

| Offset | Field | Type | Size | Description |
|:---:|:---|:---:|:---:|:---|
| 0 | `header` | uint8[2] | 2B | Magic packet header (`0xAA 0x55`) |
| 2 | `seq_num` | uint32_t | 4B | Monotonically incrementing packet counter |
| 6 | `timestamp_ms`| uint32_t | 4B | ESP32 hardware monotonic uptime (milliseconds) |
| 10 | `left_count` | int32_t | 4B | Left knee cumulative encoder quadrature count |
| 14 | `right_count`| int32_t | 4B | Right knee cumulative encoder quadrature count |
| 18 | `left_angle` | float32 | 4B | Left knee calibrated flexion angle (degrees) |
| 22 | `right_angle`| float32 | 4B | Right knee calibrated flexion angle (degrees) |
| 26 | `crc16` | uint16_t | 2B | CRC-16/CCITT checksum over bytes 0-25 |

### Remote Control Commands
Host devices (desktop or mobile) transmit single-byte ASCII control characters to the ESP32:
* **`'Z'` (Zero):** Records current encoder positions as the zero-extension baseline reference ($0.0^\circ$).
* **`'S'` (Start):** Initiates telemetry transmission and logging at the default $50\text{ Hz}$ rate.
* **`'P'` (Pause):** Halts telemetry streaming while maintaining current calibration offsets.

### Live Device Settings

The measurement settings that `module1_hardware_encoder/include/config.h`
defines are only the values the firmware boots with. A host can change them
while the device runs with a newline-terminated settings line, so bench
calibration needs no rebuild and no reflash. Codec and limits:
[`shared/device_commands.py`](shared/device_commands.py); firmware parser:
`handle_config_line()` in `module1_hardware_encoder/src/main.c`.

| Command | Example | Setting | Range |
|:---|:---|:---|:---|
| `R<hz>` | `R50` | Telemetry stream rate (`TX_FREQ_HZ`) | 1–200 Hz |
| `F<ns>` | `F1000` | PCNT glitch filter width (pulse rejected as noise); 0 = off | 0–10000 ns |
| `G<ratio>` | `G2.0` | Knee angle per encoder shaft angle (brace ratio) | 0.1–10.0 |
| `D<l>,<r>` | `D1,-1` | Counting direction of each mirror-mounted encoder | ±1 |
| `C<0\|1>` | `C1` | Clamp the transmitted angle to $[0^\circ, 180^\circ]$ | 0 or 1 |

Nothing is written to the ESP32's flash: a power cycle restores the
`config.h` defaults, so whatever the bench proves should be written back into
that file. Module 2's **Device settings** panel sends these; the built-in
simulator obeys them too, so the whole path is testable without hardware.

---

## 📐 Mathematical Formulations

### 1. Rotary Encoder Angular Resolution
With 5000 Pulses Per Revolution (PPR) and 4x quadrature edge decoding executed by the ESP32 PCNT hardware counters:

$$\text{Counts Per Revolution} = 5000 \times 4 = 20{,}000\text{ counts/rev}$$

$$\Delta\theta = \frac{360.0^\circ}{20{,}000} = 0.018^\circ/\text{count}$$

$$\theta_{encoder}(t) = \left(N(t) - N_{offset}\right) \times 0.018^\circ$$

### 2. Optical Vector Dot Product Angle Calculation
Given 2D pixel coordinates for hip ($P_{hip}$), knee ($P_{knee}$), and ankle ($P_{ankle}$):

$$\vec{u} = P_{hip} - P_{knee}, \quad \vec{v} = P_{ankle} - P_{knee}$$

$$\alpha = \arccos\left(\frac{\vec{u} \cdot \vec{v}}{\|\vec{u}\| \|\vec{v}\|}\right)$$

$$\theta_{camera} = 180^\circ - \alpha$$

*(Clamped to $[-1.0, 1.0]$ prior to $\arccos$ calculation to prevent numerical domain errors).*

### 3. Quantitative Discrepancy & Statistical Agreement
* **Mean Absolute Error (MAE):** $\text{MAE} = \frac{1}{N}\sum_{i=1}^{N} |\theta_{camera}(t_i) - \theta_{encoder}(t_i)|$
* **Root Mean Square Error (RMSE):** $\text{RMSE} = \sqrt{\frac{1}{N}\sum_{i=1}^{N} (\theta_{camera}(t_i) - \theta_{encoder}(t_i))^2}$
* **Mean Bias ($\bar{d}$):** $\bar{d} = \frac{1}{N}\sum_{i=1}^{N} (\theta_{camera}(t_i) - \theta_{encoder}(t_i))$
* **Bland-Altman 95% Limits of Agreement:** $\text{LoA} = \bar{d} \pm 1.96 \cdot SD$

---

## 🚀 Quickstart

### 1. Clone & Set Up

```bash
git clone https://github.com/eyyoibo/CSE396-Group11-Knee-Goniometer.git
cd CSE396-Group11-Knee-Goniometer
```

On Windows, one script does the rest — it creates `.venv`, installs the
Module 2 and Module 3 packages and downloads the MediaPipe pose model:

```bat
run\setup.bat
```

Manually (any platform):

```bash
python -m venv .venv
.\.venv\Scripts\activate          # Windows
source .venv/bin/activate          # Linux/macOS
pip install -r module2_interface_rmse/requirements.txt
pip install -r module3_mediapipe_simulation/requirements.txt
pip install pytest flake8
python scripts/download_pose_model.py
```

### 2. Run Each Module

Every module starts on its own, and none of them needs hardware to start.
See [`run/README.md`](run/README.md) for the arguments and troubleshooting.

| Module | Script | Manual command |
|:---|:---|:---|
| 1 — Firmware | `run\module1_monitor.bat` | `pio device monitor -d module1_hardware_encoder` or `python scripts/serial_monitor.py` |
| 1 — Firmware build | `run\module1_build.bat [upload]` | `cd module1_hardware_encoder && pio run [--target upload]` |
| 2 — Desktop | `run\module2_desktop.bat` | `python -m module2_interface_rmse.src.main_window` |
| 3 — Camera | `run\module3_camera.bat` | `python -m module3_mediapipe_simulation.src.live_pipeline --camera 0` |
| 4 — Mobile | `run\module4_mobile.bat` | `cd module4_mobile_app && npm install && npx expo start` |
| All at once | `run\demo_all.bat` | — |

Without hardware: Module 2 runs with the port **Simulator (no hardware)** and
the **Simulated (encoder + noise)** camera source, Module 3 analyses a
recorded file with `--video`, and Module 4 has a mock data source in its
Settings screen. Only one program can hold a camera at a time.

### 3. Run the Tests

Each module has its own suite, and each runs without an ESP32, a camera or a
phone ([`tests/README.md`](tests/README.md)):

| Module | Script | Manual command |
|:---|:---|:---|
| 1 | `run\test_module1.bat` | gcc compiles `tests/module1_hardware_encoder/test_packet_core.c` |
| 2 | `run\test_module2.bat` | `pytest tests/module2_interface_rmse -v` |
| 3 | `run\test_module3.bat` | `pytest tests/module3_mediapipe_simulation -v` |
| 4 | `run\test_module4.bat` | `cd module4_mobile_app && npm test` |
| Shared | — | `pytest tests/shared tests/scripts -v` |
| All | `run\test_all.bat` | `pytest tests/ -v` + the two above |

### 4. Current Implementation Status

| Component | Status |
|:---|:---|
| `module1_hardware_encoder/` | Implemented: PCNT 4x decoding, CRC-16 framing, Bluetooth SPP, Z/S/P plus live R/F/G/D/C settings. **Not yet bench-validated** (counts/revolution, 5-minute rate test, calibrated angles) |
| `module2_interface_rmse/` | Implemented: receiver thread, live angle / count / velocity plots, 5 s MAE/RMSE/bias with tolerance bands, session Bland-Altman with PNG export, peak discrepancy at maximum flexion, stick figure, camera pairing, CSV recording, device settings panel, built-in ESP32 simulator. Hardware/camera integration and measured latency remain unvalidated |
| `module3_mediapipe_simulation/` | Implemented: capture with camera discovery, MediaPipe Tasks pose landmarker, knee and ankle angles, causal and zero-phase filters, overlay + HUD, CSV log. **Real-camera performance and accuracy remain unvalidated** |
| `module4_mobile_app/` | Implemented: Bluetooth SPP, dial gauge, Z/S/P control, history and CSV export; runs in mock mode without hardware. **Physical Android-device validation remains uncompleted.** Sends the three single-byte commands only, not the new settings lines |
| `shared/` | Implemented: packet parser and stream decoder, synthetic 28-byte generator (serial / TCP), device command codec |
| Tests | Module 1–3, shared and script tests under `tests/`, plus Module 4 Jest tests co-located under `module4_mobile_app/`. CI runs the firmware C and Python suites; Module 4 Jest runs through `run/test_module4.bat` or `npm test` |
| Experimental results | Open: the 15-participant protocol in `docs/experiment_protocol.md` has not been run yet |

The whole desktop path can be demonstrated today without an ESP32 or a
camera, through the simulator and the simulated camera source.

---

## 📋 Project Management & Development Guidelines

* **System Architecture & Data Contracts:** [`ARCHITECTURE.md`](ARCHITECTURE.md)
* **Contribution & Branching Rules:** [`CONTRIBUTING.md`](CONTRIBUTING.md)
* **Agent & Developer Guidelines:** [`AGENTS.md`](AGENTS.md) and [`.github/copilot-instructions.md`](.github/copilot-instructions.md)
* **Pre-Written Issue Catalog:** [`docs/issues/`](docs/issues/) (16 issues ready for GitHub Projects)

---

## 📄 License
This project is open-source software licensed under the [MIT License](LICENSE).
Copyright (c) 2024-2026 İbrahim Halil Doğan, Mert Canoğlu, Cem Baygın, Cansu Bulut, Mertalp Ovalı.
