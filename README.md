# Dual-Encoder Wireless Knee Goniometer & Markerless Single-Camera Pose Estimation Comparison System

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C11 and C++17](https://img.shields.io/badge/C11%20%7C%20C%2B%2B17-CMake-green.svg)](CMakeLists.txt)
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
3. **A Desktop Program:** Synchronizes both data streams, computes sliding-window RMSE/MAE, shows the person as a 2D or 3D figure from the side, plots live curves, keeps recordings per person and exports them as CSV, text, Excel and graphs. Movements can be recorded once and copied by others, who get a score out of 10.
4. **A Companion Mobile Application:** Monitoring, control and recording in the field with the same calculations.

All programs share one C library, **libkg** ([`core/`](core/)): packets, commands, angles, filters, statistics, file formats and scoring exist once and are tested once.

> [!NOTE]
> **Engineering Disclaimer:** This system is an exploratory technical validation prototype and engineering evaluation benchmark. It is not intended as a certified clinical diagnostic or therapeutic medical device.

---

## 👥 Project Team (Group 11)

Advisor: Prof. Dr. Erkan Zergeroğlu

| Name | Role / Assigned Focus |
|:---|:---|
| **İbrahim Halil Doğan** | Sensor Hardware & Power Interface, Embedded Firmware (ESP32 PCNT, Bluetooth SPP), Integration, CI/CD & Testing, Mobile App |
| **Mert Canoğlu** | Sensor Hardware & Power Interface (encoders, AM26LV32 receiver, battery & power chain), Embedded Firmware & Kinematic Transform |
| **Cem Baygın** | Optical Kinematics & Vector Processing, Desktop GUI Dashboard & Real-Time Plotter, Mobile App |
| **Cansu Bulut** | Computer Vision Landmark Detection (MediaPipe), Optical Kinematics & Vector Processing, Integration, CI/CD & Testing |
| **Mertalp Ovalı** | Computer Vision Landmark Detection (MediaPipe), Desktop GUI Dashboard & Real-Time Plotter |

Assignments follow the six modules of the submitted project proposal. Their
mapping onto the folders of this repository:

| Repository folder | Proposal module(s) | Owners |
|:---|:---|:---|
| `module1_hardware_encoder/` | 1. Sensor Hardware & Power Interface · 2. Embedded Firmware & Kinematic Transform | İbrahim Halil Doğan, Mert Canoğlu |
| `module2_desktop/` | 5. GUI Dashboard & Real-Time Plotter | Cem Baygın, Mertalp Ovalı |
| `module3_vision/` | 3. Computer Vision Landmark Detection · 4. Optical Kinematics & Vector Processing | Mertalp Ovalı, Cansu Bulut, Cem Baygın |
| `core/`, `tools/`, `tests/`, CI | 6. Integration, CI/CD & Testing | İbrahim Halil Doğan, Cansu Bulut |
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

    subgraph M3["MODULE 3: Camera Pipeline (C++)"]
        CAM["720p @ 30 FPS RGB Camera"] --> OCV["OpenCV Video Capture"]
        OCV --> MP["MediaPipe Pose Landmark Detector"]
        MP --> ANG["2D Vector Angle & One Euro Filters (libkg)"]
        ANG --> SIM["Overlay and Side Panel"]
    end

    subgraph M2["MODULE 2: Desktop Program (C++, Qt 6)"]
        BT -->|28-byte Telemetry Stream| GUI["Main Window, 2D / 3D Figure"]
        ANG -->|Time-Aligned Optical Angle| GUI
        GUI --> STATS["Live Analysis: Sliding 5s Window RMSE & MAE"]
        STATS --> BA["Bland-Altman Agreement Analyzer"]
        GUI --> CSV["Recordings per Person, Excel / Text Export"]
        GUI --> MOV["Movements to Copy, Score out of 10"]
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
core/                       libkg, C11: every calculation, used by all programs
core/report/                exported reports (Excel, text), C11 with libxlsxwriter; desktop, phone, web
module1_hardware_encoder/   ESP32 firmware, wiring and assembly guides
module2_desktop/            desktop program, C++17 with Qt 6
module3_vision/             camera pipeline, C++17 with OpenCV and MediaPipe
module4_mobile_app/         phone app, React Native; libkg through JNI and WebAssembly
tools/                      console tools: bench test, serial monitor, data generator, analysis
tests/                      tests of all C and C++ code, reference data
run/                        Windows scripts: set up, start, test
docs/                       experiment protocol, engineering decisions, porting notes, issues
cmake/, CMakeLists.txt, CMakePresets.json
```

Every module has a README. The first version of Modules 2 and 3 was written in Python; its last
state is commit `94dfbca`. How it was moved and what behaves differently:
[`docs/porting/`](docs/porting/).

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
[`core/include/kg/commands.h`](core/include/kg/commands.h); firmware parser:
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
that file. Module 2 sends them (*Settings, Device*); the built-in simulated board
obeys them too, so the whole path is testable without hardware.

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

### 1. Clone and set up

```bat
git clone https://github.com/eyyoibo/CSE396-Group11-Knee-Goniometer.git
cd CSE396-Group11-Knee-Goniometer
run\setup.bat
```

`setup.bat` needs [MSYS2](https://www.msys2.org/). It installs the compiler, Qt, OpenCV and
libxlsxwriter, downloads MediaPipe with its pose model, and builds everything.

Linux (Ubuntu 24.04):

```bash
sudo apt install cmake ninja-build g++ qt6-base-dev libqt6opengl6-dev libgl1-mesa-dev \
    libxlsxwriter-dev libopencv-dev
cmake -P module3_vision/download_deps.cmake
cmake --preset linux && cmake --build --preset linux && ctest --preset linux
```

### 2. Start

| Module | Script | Without hardware |
|:---|:---|:---|
| 1, firmware | `run\module1_build.bat [upload]`, `run\module1_monitor.bat`, `run\module1_bench_test.bat` | |
| 2, desktop | `run\module2_desktop.bat` | port *Simulator*, camera *Simulated camera* |
| 3, camera window | `run\module3_camera.bat` | `--video FILE` |
| 4, phone | `run\module4_mobile.bat` | mock data in its Settings |

Details: [`run/README.md`](run/README.md). Only one program can use a camera at a time.

### 3. Test

`run\test_all.bat`, or one module with `run\test_module1.bat` to `test_module4.bat`. No test needs
a board, a camera or a phone: [`tests/README.md`](tests/README.md).

### 4. Status

| Part | State |
|:---|:---|
| Module 1 | Implemented, compiled. **Not validated on the bench** (counts per turn, long rate test, calibrated angles) |
| Module 2 | Implemented, tested with the simulated board and camera. **Not tried with the real board and a real camera together** |
| Module 3 | Implemented; compared with the Python version on recorded videos. **Accuracy against the encoder is not measured** |
| Module 4 | Implemented; the Android package is built. **Not tried on a phone with the board** |
| Camera calibration | Open; the guide in the program has an empty page for it |
| Experiment | Open: the 15-participant protocol in [`docs/experiment_protocol.md`](docs/experiment_protocol.md) |

---

## 📋 Project Management & Development Guidelines

* **Decisions and alternatives, for the report:** [`docs/engineering_decisions.md`](docs/engineering_decisions.md)
* **State of the work, what is open and what was not tried on hardware:** [`docs/porting/handover.md`](docs/porting/handover.md)
* **System Architecture & Data Contracts:** [`ARCHITECTURE.md`](ARCHITECTURE.md)
* **Contribution & Branching Rules:** [`CONTRIBUTING.md`](CONTRIBUTING.md)
* **Agent & Developer Guidelines:** [`AGENTS.md`](AGENTS.md) and [`.github/copilot-instructions.md`](.github/copilot-instructions.md)
* **Pre-Written Issue Catalog:** [`docs/issues/`](docs/issues/) (16 issues ready for GitHub Projects)

---

## 📄 License
This project is open-source software licensed under the [MIT License](LICENSE).
Copyright (c) 2024-2026 İbrahim Halil Doğan, Mert Canoğlu, Cem Baygın, Cansu Bulut, Mertalp Ovalı.
