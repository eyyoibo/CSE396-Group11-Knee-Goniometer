# System Architecture & Technical Specifications

This document outlines the end-to-end system architecture, hardware-software interfaces, data protocols, and algorithmic pipelines of the **Dual-Encoder Wireless Knee Goniometer & Markerless Pose Estimation Comparison System**.

---

## 1. System Overview

The system captures knee flexion-extension kinematics using two independent modalities to evaluate the real-world tracking fidelity of single-camera markerless computer vision against dedicated wearable mechanical rotary encoders:

```text
┌─────────────────────────────────────────────────────────────────┐
│                      SYSTEM ARCHITECTURE                        │
├─────────────┬──────────────┬───────────────┬────────────────────┤
│  MODULE 1   │  MODULE 2    │   MODULE 3    │     MODULE 4       │
│  Hardware & │  Desktop GUI │   Computer    │     Mobile App     │
│  Firmware   │  & Real-Time │   Vision &    │     (React         │
│  (ESP-IDF)  │  Analytics   │   Pose (MP)   │      Native)       │
├─────────────┴──────────────┴───────────────┴────────────────────┤
│                       core/ (libkg, C11)                        │
│  Packets, commands, angles, filters, statistics, pose, scoring  │
└─────────────────────────────────────────────────────────────────┘
```

---

## 2. Detailed Data Flows

### A. Mechanical Telemetry Pipeline (Module 1 → Module 2 / Module 4)

```mermaid
sequenceDiagram
    participant Enc as Rotary Encoders (Left/Right)
    participant Diff as AM26LV32 Line Receiver
    participant ESP as ESP32 PCNT & CPU
    participant Host as Desktop GUI (M2) / Mobile (M4)

    Enc->>Diff: Differential Quadrature Signals (A, /A, B, /B)
    Diff->>ESP: Single-Ended 3.3V Logic Levels
    ESP->>ESP: Hardware Counter 4x Decoding (20,000 counts/rev)
    ESP->>ESP: Frame 28-byte Binary Packet @ 50 Hz default rate
    ESP->>Host: Stream over Bluetooth Classic SPP (RFCOMM)
    Host->>ESP: Single-byte Z/S/P controls; newline-terminated R/F/G/D/C settings
```

1. **Sensors:** Two incremental rotary encoders (5000 PPR), one per knee, are mounted at the hinge of a knee brace on the lateral side of each knee joint (single-axis hinge or geared two-joint brace; to be decided).
2. **Noise Immunity:** The differential outputs ($A, \bar{A}, B, \bar{B}$) pass through a single AM26LV32 3.3 V differential line receiver (one receiver per channel, four in total) to reject common-mode electromagnetic noise; $120\,\Omega$ termination is only needed for cables longer than about 1.5 m.
3. **Hardware Pulse Counting:** An ESP32 microcontroller uses its dedicated hardware Pulse Counter (PCNT) peripheral in 4x edge-counting mode. This achieves $5000 \times 4 = 20{,}000$ counts per revolution ($\approx 0.018^\circ$ step resolution) without CPU cycle overhead.
4. **Firmware State Machine:** Operates on FreeRTOS with a 20 ms ($50\text{ Hz}$) default telemetry task period, adjustable at runtime. It reads the cumulative pulse counter, converts counts to calibrated angles, computes CRC-16, and transmits the binary payload.

---

### B. Optical Pose Estimation Pipeline (Module 3)

```mermaid
flowchart LR
    CAM["720p @ 30 FPS Camera"] --> CAP["OpenCV Frame Capture"]
    CAP --> RGB["BGR to RGB Conversion"]
    RGB --> MP["MediaPipe Pose (BlazePose)"]
    MP --> LM["Landmarks: Hip(23/24), Knee(25/26), Ankle(27/28)"]
    LM --> VEC["2D Vector Dot Product Math"]
    VEC --> SYNC["Encoder angle at the time of the picture"]
    SYNC --> OUT["Comparison: MAE, RMSE, Bland-Altman"]
    VEC --> FILT["Median and One Euro filter"]
    FILT --> SHOW["Displayed angle"]
    MP --> POSE["Side pose from all 33 landmarks"]
    POSE --> FIG["2D and 3D figure"]
```

1. **Camera Geometry:** A monocular RGB camera captures 720p (1280x720) @ 30 FPS sagittal video placed perpendicular to the motion plane at hip height, with the person visible from the shoulders to the feet (distance: $2.5 - 3.0\text{ m}$).
2. **Landmark Detection:** Google MediaPipe Pose extracts 2D normalized coordinates for the camera-facing limb:
   - Hip ($P_{hip}$): Index 23 (Left) or 24 (Right)
   - Knee ($P_{knee}$): Index 25 (Left) or 26 (Right)
   - Ankle ($P_{ankle}$): Index 27 (Left) or 28 (Right)
3. **Vector Trigonometry:**
   $$\vec{u} = P_{hip} - P_{knee}, \quad \vec{v} = P_{ankle} - P_{knee}$$
   $$\alpha = \arccos\left(\text{clip}\left(\frac{\vec{u} \cdot \vec{v}}{\|\vec{u}\| \|\vec{v}\|}, -1.0, 1.0\right)\right)$$
   $$\theta_{camera} = 180^\circ - \alpha$$
4. **Quality and filtering:**
   - A joint counts as seen from a visibility of $0.6$ on and as lost below $0.4$, so it does not flicker between the two. The angle needs hip, knee and ankle.
   - The measured angle is not filtered; it is the one compared with the encoder by default. A smoothed angle (running median, then a One Euro filter, which smooths a still leg more than a moving one) is calculated beside it for the display.
   - The figures get all 33 landmarks as a side pose of joint angles (`core/include/kg/side_pose.h`). If nobody is seen, the figure holds its pose for a moment and then returns to standing instead of following wrong landmarks.

---

### C. Temporal Synchronization & Cross-Modal Comparison

The encoder stream ($50\text{ Hz}$, $\Delta t = 20\text{ ms}$) and the camera ($30\text{ FPS}$, $\Delta t \approx 33.3\text{ ms}$) have different rates (`core/include/kg/comparison.h`):
1. Every packet carries the milliseconds since the ESP32 started; every picture carries the time at which it was read, on the monotonic clock of the computer.
2. The packets are put on the computer's clock with the smallest delay seen in the last 500 packets. This removes most of the varying Bluetooth delay.
3. The encoder angle is interpolated linearly at the time of the picture, never across a gap of more than $60\text{ ms}$:
   $$\theta_{enc}(t_{cam}) = \text{interp}\left(t_{cam}, t_{enc}, \theta_{enc}\right)$$
4. A constant delay of the camera can be entered in the settings. It is not measured automatically.

### D. Movements to copy

`core/include/kg/movement.h` turns a recording of encoder and camera into a template: waiting time cut off, repetitions found, aligned in time and averaged, with a tolerance. A later try is scored out of 10: course 4, depth 3, tempo 1.5, left and right alike 1.5. Because different movements can have the same knee angles, the lean of trunk, thighs and shanks seen by the camera is compared as well and reduces the score, down to 0 for another movement. Without the camera at most 6 of 10 points are given.

---

## 3. Communication Protocol (28-Byte Binary Frame)

```text
+--------+--------+--------+--------+--------+--------+--------+--------+
| 0xAA   | 0x55   | SeqNum (4B)     | TimeMS (4B)     | LeftCount (4B)  |
+--------+--------+--------+--------+--------+--------+--------+--------+
| RightCount (4B) | LeftAngle (4B)  | RightAngle (4B) | CRC16 (2B)      |
+--------+--------+--------+--------+--------+--------+--------+--------+
Total: 28 Bytes @ 50 Hz default rate (~1.4 KB/s throughput)
```

### Struct Layout (Little-Endian)
```c
typedef struct __attribute__((packed)) {
    uint8_t  header[2];      // 0xAA, 0x55
    uint32_t seq_num;        // Incremental sequence counter
    uint32_t timestamp_ms;   // Milliseconds since ESP32 boot
    int32_t  left_count;     // Cumulative encoder counts (left)
    int32_t  right_count;    // Cumulative encoder counts (right)
    float    left_angle;     // Calibrated knee angle in degrees (left)
    float    right_angle;    // Calibrated knee angle in degrees (right)
    uint16_t crc16;          // CRC-16/CCITT over bytes 0-25
} telemetry_packet_t;
```

---

## 4. Quantitative Discrepancy & Statistical Analysis

Module 2 evaluates real-time tracking agreement across functional tasks:

1. **Sliding-Window Metrics (5-second buffer):**
   $$\text{RMSE} = \sqrt{\frac{1}{N}\sum_{i=1}^{N} \left(\theta_{cam}(t_i) - \theta_{enc}(t_i)\right)^2}$$
   $$\text{MAE} = \frac{1}{N}\sum_{i=1}^{N} |\theta_{cam}(t_i) - \theta_{enc}(t_i)|$$

2. **Session Summary Metrics:**
   - Mean Discrepancy / Bias ($\bar{d}$)
   - Peak Flexion Discrepancy ($\Delta\theta_{peak}$)
   - Bland-Altman $95\%$ Limits of Agreement ($\bar{d} \pm 1.96 \cdot SD$)

---

## 5. Technology Stack Summary

| Subsystem | Technologies & Libraries | Languages |
|:---|:---|:---|
| **core (libkg)** | none, only the C standard library | C11 |
| **Module 1 (Firmware)** | ESP-IDF v5.3, FreeRTOS, PCNT Driver, Bluetooth Classic SPP | C11 |
| **Module 2 (Desktop)** | Qt 6 Widgets, OpenGL 3.3, libxlsxwriter | C++17, C11 |
| **Module 3 (Camera)** | OpenCV 4.6 or 5, MediaPipe Pose 0.10.35 through its C API | C++17, C11 |
| **Module 4 (Phone)** | React Native (Expo), react-native-bluetooth-classic, libkg through JNI and WebAssembly | TypeScript, C, Kotlin |
| **Build and tests** | CMake, CTest, Jest, GitHub Actions | C, C++, TypeScript |
