# Module 3: Simulation & MediaPipe Pose Angle Estimation

## Overview

This module implements the markerless optical motion capture pipeline. Utilizing a monocular RGB camera (720p, 1280x720 @ 30 FPS) positioned in the sagittal plane, it tracks lower-extremity body landmarks using Google MediaPipe Pose (BlazePose). Flexion-extension knee angles are computed through 2D vector kinematics, filtered with a low-pass Butterworth filter to suppress optical jitter, and time-aligned with the 50 Hz hardware encoder telemetry via linear timestamp interpolation.

Additionally, it renders a real-time 2D schematic kinematic skeleton overlay and live HUD on the video stream.

---

## Computer Vision Pipeline

1. **Frame Capture:** OpenCV `VideoCapture` (live camera or recorded video). Live capture requests MJPG compression and a 1-frame buffer for low latency, then reads back the resolution/FPS the driver actually accepted. Timestamps: `time.perf_counter()` for a camera, the frame position (`CAP_PROP_POS_MSEC`) for a video file.
2. **Preprocessing:** BGR to RGB conversion, wrapped in an `mp.Image`.
3. **Landmark Extraction:** MediaPipe **Tasks API** `PoseLandmarker` in `VIDEO` running mode (tracking between frames, monotonic millisecond timestamps). Extracts 2D normalized coordinates for the lower-limb joints:
   - Hip: `LEFT_HIP (23)` or `RIGHT_HIP (24)`
   - Knee: `LEFT_KNEE (25)` or `RIGHT_KNEE (26)`
   - Ankle: `LEFT_ANKLE (27)` or `RIGHT_ANKLE (28)`
   - Foot index: `LEFT_FOOT_INDEX (31)` or `RIGHT_FOOT_INDEX (32)` (for the ankle angle)
4. **Camera-facing leg selection:** with a single side camera the far leg is partly hidden, so the leg with the higher mean hip/knee/ankle visibility is measured (`--side auto`). A 0.1 hysteresis margin prevents flickering between legs. The subject turns around to record the other knee.
5. **Pixel conversion:** MediaPipe coordinates are normalized separately on each axis (x / width, y / height). They are converted to pixels **before** the angle is computed; on a 16:9 frame, angles from normalized coordinates are wrong.
6. **Visibility & Occlusion Screening:** Frames with visibility below $0.6$ on any key joint are flagged as invalid (`valid = 0`, angle `NaN`) and excluded from discrepancy calculations. Degenerate geometry (two landmarks on the same pixel) also returns `NaN`, never $0^\circ$.

---

## Mathematical Formulations

### 1. Vector Dot Product Angle Calculation
From extracted sagittal joint coordinates:
$$\vec{u} = P_{hip} - P_{knee}$$
$$\vec{v} = P_{ankle} - P_{knee}$$

$$\cos(\alpha) = \text{clip}\left(\frac{\vec{u} \cdot \vec{v}}{\|\vec{u}\| \|\vec{v}\|}, -1.0, 1.0\right)$$
$$\alpha = \arccos(\cos(\alpha)) \cdot \frac{180^\circ}{\pi}$$
$$\theta_{camera} = 180^\circ - \alpha$$

*(Anatomical straight-leg standing position corresponds to approximately $0^\circ$ flexion).*

### 1b. Ankle Angle
From knee, ankle and foot index (toe) points, with the same function:
$$\theta_{ankle} = \text{compute\_angle}(P_{knee}, P_{ankle}, P_{foot}) - 90^\circ = 90^\circ - \beta$$
where $\beta$ is the interior angle between shank and foot. Positive = dorsiflexion (toes towards the shin), negative = plantarflexion. MediaPipe's ankle and foot-index points are not exactly on the anatomical foot axis, so a neutral stance usually reads a few degrees off zero: compare changes, or subtract the neutral-stance value. The ankle is valid only when knee, ankle and foot index are all above the visibility threshold.

### 2. Jitter Attenuation (Butterworth Low-Pass Filter)
Human joint kinematics typically operate below 6 Hz. A 2nd-order digital Butterworth filter is applied:
- Cutoff frequency ($f_c$): $6.0\text{ Hz}$
- Sampling rate ($f_s$): $30\text{ Hz}$ (Camera frame rate)
- **Offline (final comparison):** zero-phase forward-backward filtering (`AngleCalculator.apply_butterworth_filter`, `scipy.signal.filtfilt`). Needs the whole recording.
- **Live display:** causal `OnlineButterworthFilter` (`scipy.signal.lfilter` with kept state), one sample at a time; adds a small phase delay, so it is used only for the on-screen value. The CSV always keeps the raw angle as well.

### 3. Temporal Synchronization & Interpolation
To compare 30 FPS optical angles with 50 Hz encoder telemetry:
- Hardware uptime timestamps and PC system timestamps are aligned at session start.
- `np.interp` linearly interpolates optical angles onto the continuous 50 Hz hardware timestamps.
- Missing or occluded frames are preserved as `NaN` values to avoid interpolation artifacts.

---

## 2D Kinematic Simulation Overlay

The rendering engine overlays the following graphics onto the real-time video feed:
* **Segment Links (Bones):** Color-coded lines connecting Hip $\rightarrow$ Knee $\rightarrow$ Ankle.
* **Joint Centers:** Circular highlights at detected landmark positions.
* **Angle Arc:** Dynamic arc centered at the knee joint indicating measured flexion.
* **HUD Information Panel:** Semi-transparent panel showing:
  - Instantaneous Knee Angle (degrees)
  - Landmark Visibility Score ($0.0 - 1.0$)
  - Live Processing FPS
  - Session Frame Counter

---

## Running the Live Pipeline

On Windows, the scripts in [`../run/`](../run/) wrap all of this:

```bat
run\setup.bat                        :: once: .venv + packages + pose model
run\module3_camera.bat               :: start the camera application
run\module3_camera.bat --camera 1    :: extra arguments go to the pipeline
run\test_module3.bat                 :: this module's own test suite
```

Manually, from the repository root:

```bash
pip install -r module3_mediapipe_simulation/requirements.txt
python scripts/download_pose_model.py            # once; saves models/pose_landmarker_full.task

# live camera, auto-selected leg, CSV log
python -m module3_mediapipe_simulation.src.live_pipeline --camera 0 --csv trial01.csv

# recorded video, force the right leg, no window
python -m module3_mediapipe_simulation.src.live_pipeline --video trial01.mp4 --side right --no-display --csv trial01.csv
```

Press `q` or `ESC` to stop. Useful options: `--width/--height/--fps` (default 1280x720 @ 30, the team camera's native mode), `--visibility 0.6`, `--cutoff 6.0`, `--model path/to/pose_landmarker_lite.task` (faster) or `_heavy` (more accurate; download with `--variant`).

CSV columns: `timestamp_s, frame, side, visibility, angle_raw_deg, angle_filtered_deg, valid, ankle_raw_deg, ankle_filtered_deg, ankle_valid`. Invalid frames leave the angle columns empty.

Other applications (e.g. the Module 2 desktop app) use the pipeline through `pose_stream.PoseStream`, which returns one frame's knee/ankle angles, the full pose (`landmarks`: 33 `(x, y, z, visibility)` tuples, plus `frame_aspect`, and `world_landmarks`: the same pose in metres centred between the hips, or `None`) and an annotated preview image per `read()` call, so they do not import OpenCV or MediaPipe themselves.

### Which camera index?

OpenCV identifies cameras only by index, and the numbering is not stable
across machines (a laptop's built-in camera is usually 0, an external USB
camera 1). `camera_capture.list_cameras()` probes indices 0–5 and returns
only those that actually deliver a frame, with the resolution and FPS the
driver reports — an index can report itself as "open" and never produce an
image, which is what happens with virtual cameras or a device another
application is holding. Module 2's **Rescan** button is this function; from a
terminal:

```bash
python -c "from module3_mediapipe_simulation.src.camera_capture import list_cameras; print(list_cameras())"
```

Live capture tries DirectShow first on Windows and falls back to the default
backend, because the default Windows backend (Media Foundation) can hang while
opening some USB webcams. Elsewhere the platform default is used.

### Static accuracy test

Hold the knee still at known angles (e.g. 0, 30, 60, 90 deg, ~5 s each, measured with a goniometer) while recording a CSV, then:

```bash
python scripts/analyze_static_holds.py sag_diz_01.csv --ref 0 30 60 90 --plot sag_diz_01.png
```

The script detects the still periods automatically, averages the middle of each hold and prints per-hold error, MAE, RMSE, bias and max error. If the number of holds found differs from `--ref`, check the plot and adjust `--max-std` / `--min-hold`.

> MediaPipe 0.10.30+ no longer includes the legacy `mp.solutions.pose` API; this module uses the Tasks API, which needs the downloaded `.task` model file (git-ignored).

## Dependencies & Installation

```bash
pip install -r requirements.txt
```

| Package | Minimum Version | Description |
|---|---|---|
| `mediapipe` | $\ge 0.10.14, < 0.11$ | Pose Landmarker (BlazePose) via the Tasks API |
| `opencv-python` | $\ge 4.8.0$ | Video capture and real-time graphics rendering |
| `numpy` | $\ge 1.24.0$ | Vector trigonometry and array interpolation |
| `scipy` | $\ge 1.11.0$ | Butterworth filter design and signal processing |

---

## TODO Checklist

- [x] Implement vector angle calculation in `angle_calculator.py` (NaN on degenerate input)
- [x] Implement Butterworth filter in `angle_calculator.py`
- [x] Implement linear interpolation in `angle_calculator.py`
- [x] Implement 2D schematic skeleton and HUD overlay in `simulation_renderer.py`
- [x] Causal online Butterworth filter for live display
- [x] OpenCV capture (camera or video file, MJPG, 1-frame buffer) in `camera_capture.py`
- [x] MediaPipe Pose Landmarker wrapper, pixel conversion and camera-facing leg selection in `pose_detector.py`
- [x] Live pipeline with overlay, FPS and CSV log in `live_pipeline.py`
- [ ] First run with a real camera and the downloaded model; confirm >= 25 FPS (needs a real camera)
- [ ] Validate angular accuracy against known reference angle templates (needs a real camera)
- [x] Ankle angle from knee - ankle - foot index (`AngleCalculator.compute_ankle_angle`)
- [ ] Validate the ankle angle against a goniometer / inclinometer (needs bench validation)
