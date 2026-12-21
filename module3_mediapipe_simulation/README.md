# Module 3: Simulation & MediaPipe Pose Angle Estimation

## Overview

This module implements the markerless optical motion capture pipeline. Utilizing a monocular RGB camera (720p, 1280x720 @ 30 FPS) positioned in the sagittal plane, it tracks lower-extremity body landmarks using Google MediaPipe Pose (BlazePose). Flexion-extension knee angles are computed through 2D vector kinematics, filtered with a low-pass Butterworth filter to suppress optical jitter, and time-aligned with the 50 Hz hardware encoder telemetry via linear timestamp interpolation.

Additionally, it renders a real-time 2D schematic kinematic skeleton overlay and live HUD on the video stream, and a side panel next to the video with a leg-shaped angle gauge, a 10 s plot and the session range.

**What is a library and what is our code:** MediaPipe only finds the body landmarks in each frame. Everything after that is implemented in this module: pixel conversion, leg selection, the angle formula, the Butterworth filter (coefficients and difference equation), forward-backward filtering, the interpolation onto encoder timestamps and the panel geometry. SciPy and `np.interp` are used only in the tests, as references the own code is checked against.

---

## Computer Vision Pipeline

1. **Frame Capture:** OpenCV `VideoCapture` (live camera or recorded video). Live capture requests MJPG compression and a 1-frame buffer for low latency, then reads back the resolution/FPS the driver actually accepted. Timestamps: `time.perf_counter()` for a camera, the frame position (`CAP_PROP_POS_MSEC`) for a video file.
2. **Preprocessing:** BGR to RGB conversion, wrapped in an `mp.Image`.
3. **Landmark Extraction:** MediaPipe **Tasks API** `PoseLandmarker` in `VIDEO` running mode (tracking between frames, monotonic millisecond timestamps). Extracts 2D normalized coordinates for the lower-limb joints:
   - Hip: `LEFT_HIP (23)` or `RIGHT_HIP (24)`
   - Knee: `LEFT_KNEE (25)` or `RIGHT_KNEE (26)`
   - Ankle: `LEFT_ANKLE (27)` or `RIGHT_ANKLE (28)`
   - Foot index: `LEFT_FOOT_INDEX (31)` or `RIGHT_FOOT_INDEX (32)` (for the ankle angle)
4. **Camera-facing leg selection:** with a single side camera the far leg is partly hidden, so the leg with the higher mean hip/knee/ankle visibility is measured (`--side auto`). A hysteresis prevents flickering between legs: the other leg must be more visible by at least 0.15 for 15 frames in a row before the pipeline switches. `--side left|right` fixes the leg. The subject turns around to record the other knee.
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

### 2. Jitter Attenuation (Butterworth Low-Pass Filter, own implementation)
Human joint kinematics typically operate below 6 Hz. A 2nd-order digital Butterworth low-pass filter is applied, written without SciPy (`angle_calculator.py`).

**Coefficients** (`butterworth_lowpass_coefficients`), from the bilinear transform with frequency pre-warping:
$$K = \tan\left(\frac{\pi f_c}{f_s}\right), \qquad n = \frac{1}{1 + \sqrt{2}K + K^2}$$
$$b_0 = K^2 n, \quad b_1 = 2b_0, \quad b_2 = b_0, \qquad a_1 = 2(K^2 - 1)n, \quad a_2 = (1 - \sqrt{2}K + K^2)n$$

**Difference equation** (`OnlineButterworthFilter`, transposed direct form II, two state values per filter):
$$y_k = b_0 x_k + z_1, \qquad z_1 \leftarrow b_1 x_k - a_1 y_k + z_2, \qquad z_2 \leftarrow b_2 x_k - a_2 y_k$$
The state starts in steady state at the first valid sample ($z_2 = (b_2 - a_2)x_0$, $z_1 = (b_1 - a_1)x_0 + z_2$), so the output does not ramp up from 0. NaN samples pass through as NaN; after 5 NaN frames in a row the state is reset.

- **Offline (final comparison, $f_c = 6$ Hz):** `AngleCalculator.apply_butterworth_filter` runs the filter forwards, then backwards over the reversed output, which cancels the phase delay (zero-phase). Both ends are padded with a point-mirrored copy of the signal (9 samples) so the start-up transient falls on the padding. Each run of valid samples is filtered on its own and NaN frames stay NaN; runs of 6 samples or fewer are left unchanged.
- **Live display ($f_c = 3$ Hz):** causal, one sample at a time. A 5-frame running median (`OnlineMedianFilter`) first removes single-frame landmark spikes, then the Butterworth filter removes the remaining jitter (about 0.13 s to reach half of a step). This is the same chain Module 2's camera view uses. The CSV always keeps the raw angle as well.
- The tests check the coefficients against `scipy.signal.butter` ($10^{-12}$) and both filters against `scipy.signal.lfilter` / `filtfilt` ($10^{-9}$).

### 3. Temporal Synchronization & Interpolation (own implementation)
To compare 30 FPS optical angles with 50 Hz encoder telemetry:
- Hardware uptime timestamps and PC system timestamps are aligned at session start.
- `AngleCalculator.interpolate_to_encoder_timestamps` linearly interpolates the optical angles onto the encoder timestamps. For $t_i \le t \le t_{i+1}$:
$$\theta(t) = \theta_i + (\theta_{i+1} - \theta_i)\,\frac{t - t_i}{t_{i+1} - t_i}$$
- The encoder times are visited in sorted order while a second index walks forward through the camera frames, so each list is scanned once.
- Encoder times outside the camera recording give `NaN` (no extrapolation). If a neighbouring frame is `NaN` (occluded), the result is `NaN`, so missing frames are never bridged. Camera timestamps must be strictly increasing, otherwise a `ValueError` is raised.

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

### Side Panel (`side_panel.py`)

Drawn to the right of the video (`--no-panel` hides it). Only OpenCV drawing primitives are used; the geometry is computed in the module.
* **Leg-shaped gauge:** a schematic leg whose thigh points up and whose shank turns from straight down by the filtered knee angle (0° = straight, 90° = horizontal). The leg bends to the same side as in the video (sign of the 2D cross product of thigh and shank). Faint lines mark the session Min and Max. Without a valid pose the leg turns grey and "No valid pose" is shown.
* **Values:** current knee angle, session Min / Max / ROM, ankle angle.
* **Plot:** the last 10 s of the filtered angle (0–150°); the line breaks at frames without a valid pose.
* **One knee at a time:** only the camera-facing leg is measured (see leg selection above). When the measured leg changes, Min / Max start again and the plot line breaks, so values of the two knees are never mixed.
* **Status line:** processing FPS, share of valid frames in the last 10 s, landmark visibility, frame counter.
* **Keys:** `c` resets Min / Max, `q` or `ESC` quits.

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

Press `q` or `ESC` to stop and `c` to reset the panel's Min / Max. Useful options: `--width/--height/--fps` (default 640x480 @ 30, see Loop speed below), `--duration 30` (stop after 30 s), `--visibility 0.6`, `--cutoff 3.0` and `--median 5` (display smoothing; `--median 1` turns the median off), `--no-panel` (video only), `--model path/to/pose_landmarker_lite.task` (faster) or `_heavy` (more accurate; download with `--variant`), `--backend auto|msmf|dshow` and `--exposure / --white-balance / --focus lock|auto|<value>` (see Camera controls below).

CSV columns: `timestamp_s, frame, side, visibility, angle_raw_deg, angle_filtered_deg, valid, ankle_raw_deg, ankle_filtered_deg, ankle_valid, capture_ms, inference_ms, display_ms, fps, hip_visibility, knee_visibility, ankle_visibility, sharpness, brightness`. Invalid frames leave the angle columns empty. The timing columns say where each frame's time went: waiting for the camera (`capture_ms`), MediaPipe (`inference_ms`, including the BGR to RGB conversion) and drawing plus showing the window (`display_ms`); `fps` is the processing rate over the last 30 frames. `sharpness` (variance of the Laplacian) and `brightness` (mean grey level) describe the raw frame, so focus hunting and auto-exposure show up as changes over a still scene.

With `--csv`, a `<name>.meta.json` file is written next to the CSV: camera index, capture backend, requested and accepted resolution / FPS, model, filter settings, library versions and the `--note` text. `--record run.mp4` also saves the raw camera frames (without the overlay) from a background thread, so the same footage can be run again with `--video` after a fix. The video file stores the camera's nominal FPS although the loop may process fewer frames per second, so replay it with the frame times of its own CSV:

```bash
python -m module3_mediapipe_simulation.src.live_pipeline --video recordings/camera_baseline/still_cam1_01.mp4 --timestamps recordings/camera_baseline/still_cam1_01.csv --csv replay.csv
```

Replaying the still baseline this way reproduces its numbers (knee noise 0.78 vs 0.76 deg, drift 7.1 vs 6.9 deg), so a fix can be checked on the same footage. Keep recordings under `recordings/`, which git ignores.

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

On Windows, live capture (`--backend auto`) tries Media Foundation for at most
5 s and then DirectShow, because Media Foundation hangs while opening some
cameras (see Camera controls below). Elsewhere the platform default is used.

### Static accuracy test

Hold the knee still at known angles (e.g. 0, 30, 60, 90 deg, ~5 s each, measured with a goniometer) while recording a CSV, then:

```bash
python scripts/analyze_static_holds.py sag_diz_01.csv --ref 0 30 60 90 --plot sag_diz_01.png
```

The script detects the still periods automatically, averages the middle of each hold and prints per-hold error, MAE, RMSE, bias and max error. If the number of holds found differs from `--ref`, check the plot and adjust `--max-std` / `--min-hold`.

### Camera placement: the whole body must be in view

MediaPipe Pose first finds the person from the head and the torso, and only then tracks the joints. A camera that sees only the legs finds almost nobody. Measured on the still baseline by greying out the top of each frame (90 frames):

| Visible | Person found |
|---|---|
| Whole body | 90 of 90 |
| From the shoulders down | 88 of 90 |
| From the hips down (legs only) | 8 of 90 |

So place each camera 2.5 - 3 m away, at about hip height, looking at the leg from the side, with at least the shoulders to the feet in the picture (head to feet is best). To keep the other leg out of a measurement, choose the leg with `--side left|right` (Module 2: **Leg**) or put the second camera on the other side; do not crop the body out of the picture. Light the person, not the camera: in a dim room the A4Tech camera's auto-exposure lengthens the exposure, the image turns blue and blurs with every movement, and the frame rate drops with it. Measured with the same camera: 30 FPS in the lab at midday, 10 - 15 FPS in a room lit by one lamp in the evening, where every fixed exposure from -9 to -5 still gave 15 FPS (the driver keeps its own limit). If `capture_ms` in the CSV is above about 40 ms, add light.

When nobody is found for 3 s, the pipeline says so in the window and in the terminal (`no person found for 3 s; show the body at least from shoulders to feet`). `list_cameras` watches each camera for up to 1 s before calling it dark, because webcams deliver black frames for a moment after opening. Stop a run with `q` in the window or Ctrl+C in the terminal; both keep the CSV, the run info and the video, and put the camera's controls back to automatic.

**Upside-down cameras.** The team laptop's camera 0 delivers its image upside down through DirectShow (Media Foundation, which would apply the driver's rotation, hangs on it). MediaPipe still finds an upside-down person (150 of 150 frames, knee angle within 0.8 deg on average), but the overlay and the side panel are upside down. `--rotate 180` (Module 2: **Rotate**) turns every frame; 90 and 270 are for a camera mounted sideways. The recorded video and the CSV use the rotated frame.

### Camera controls (issue #75)

Auto-exposure and auto white balance re-adjust whenever the scene changes, for example when the subject moves, so a still scene can change brightness and the landmarks jitter with it. By default (`lock`) the pipeline lets the automatic controls settle for 1.5 s when the camera opens, then holds them:

1. The settled brightness is the target. The camera is switched to manual exposure at the value the driver reports and, if the brightness is off by more than 15 %, the exposure is searched by bisection. Exposures that would lower the FPS are not tried.
2. The chosen exposure is held for 1 s and measured again. Some drivers apply it late and the image turns white. Only a value that keeps the brightness and at least 80 % of the FPS is kept; otherwise auto-exposure stays on.
3. White balance is locked at the reported temperature if the colour (blue / red) stays within 10 %. Focus is locked with autofocus off where the driver exposes it.
4. Every locked control is put back to automatic when the camera closes, because drivers keep these settings for the next application.

The outcome is printed (`Camera controls: exposure locked -11, white balance unsupported, focus unsupported`), shown in the Module 2 status line and saved in `.meta.json` under `camera_controls`. Module 2's camera panel has the same choice (**Exposure**: Lock after settling / Automatic) and the **Backend**. `--exposure auto --white-balance auto --focus auto` leaves the driver alone; a number sets a manual value.

**Which camera is which.** Windows numbers the cameras in the order it finds them, and the numbers change when a camera is plugged in or out: the A4Tech side camera was index 1 in the baseline and became index 2 when the Logitech C270 was connected. List the current numbers before a session:

```bash
python -c "from module3_mediapipe_simulation.src.camera_capture import list_cameras; [print(l) for _, l in list_cameras()]"
```

With the three cameras of the team laptop connected (18 Dec 2026):

```text
Camera 0 - 640x480 (DSHOW)                                     laptop camera
Camera 1 - 640x480 (DSHOW) - dark image: lens covered?         Logitech C270 HD WebCam (new, lens was covered)
Camera 2 - 640x480 @ 30 FPS (MSMF)                             A4Tech USB2.0 PC Camera J (side camera of the baseline)
```

Module 2's camera list (Scan) shows the same labels. **Backend `auto`** tries Media Foundation for at most 5 s and then DirectShow: Media Foundation hangs while opening the laptop camera and the C270 at any resolution, which used to freeze both the pipeline and Module 2's scan; DirectShow opens them, and the scan now takes about 15 s. A camera whose image is black (mean grey level below 15) is flagged in the list and its exposure and white balance are never locked, since a value measured with the lens covered is wrong once it is uncovered.

Measured on the team's cameras (18 Dec 2026, OpenCV 5.1; indices as in the baseline, before the C270 was connected):

| Camera | Backend | Mode | Focus | Manual exposure | White balance | Result of `lock` |
|---|---|---|---|---|---|---|
| Camera 1 (side camera of the baseline) | Media Foundation (default) | 640x480 @ 30 | not exposed (fixed focus) | depends on the light: at 106 grey levels every value down to the driver minimum turned the image white (213); at 159 grey levels -11 matched auto and held for 30 s | not exposed | rejected in the dimmer light, locked at -11 in the brighter one (30 s run: brightness 158 - 160) |
| Camera 1 | DirectShow | 640x480 @ 30 | not exposed | white after about 0.5 s, 16 FPS | reported value shifts the colour | both rejected, stay auto |
| Camera 0 | DirectShow | 1280x720 @ 10 | not exposed | works, but matching the auto brightness needs 1/8 s (8 FPS) | reported value shifts the colour | both rejected, stay auto |
| Camera 0 | Media Foundation | - | - | - | - | opening hangs (known driver problem); `auto` falls back to DirectShow |
| Logitech C270 (index 1 since 18 Dec) | DirectShow | 1280x720 @ 9 - 14, 640x480 @ 14 - 30 | not exposed | accepted (-7 ... -1), but the lens was covered: even 1/2 s gave a black image | reported but not checked yet | rejected as too dark; to be measured once it sees the scene |
| Logitech C270 | Media Foundation | - | - | - | - | opening hangs; `auto` falls back to DirectShow |

So neither camera has a focus that can drift: both are fixed-focus, and the sharpness changes of the baseline came from exposure and gain. Whether the exposure can be held depends on the camera and on the light, which is why every lock is verified on the image and printed: camera 1 held it in the brighter lab light, camera 0 never without losing FPS. Where the lock is rejected auto-exposure stays on, and the remaining jitter is handled by the landmark smoothing (#77). The `lock` path is what a camera with working manual controls will use; it is covered by tests with a simulated driver. With a rejected lock the camera takes about 9 - 12 s to open instead of 2 s; pass `--exposure auto --white-balance auto` (or choose Automatic in Module 2) to skip the check on these cameras.

**Light.** Camera 1 keeps 30 FPS in the lab light (mean grey level 100 - 150). Auto-exposure lengthens the exposure in dim light and the frame rate drops with it; if `Processed %` in `analyze_camera_run.py` falls or `capture_ms` rises above about 33 ms, add light rather than changing the exposure.

### Loop speed (issue #76)

Where the time of one frame went, before and after (same 300-frame clip of the still baseline, window and side panel on, team laptop CPU, full model):

| | Capture ms | Inference ms | Display ms | Loop ms | FPS |
|---|---|---|---|---|---|
| Before (code of the baseline) | 2.1 | 31.0 | 13.2 | 46.3 | 21.6 |
| After | 2.1 | 29.7 | 3.8 | 35.6 | 28.1 |

What changed:

- **Side panel drawn every third frame.** Its state still takes every sample; only the image is reused in between (about 6 ms saved). It updates 10 times per second, which is more than the numbers can be read at.
- **`cv2.pollKey` instead of `cv2.waitKey(1)`.** `waitKey(1)` waits for the Windows timer: about 5 ms per frame.
- **Panel background copied instead of built.** `np.full` with a colour took 1.6 ms, a copy takes 0.05 ms.
- **Sharpness measured with a 16-bit Laplacian and `meanStdDev`.** Same value, 1.0 instead of 4.4 ms (the #74 column).
- **Camera read in a background thread** that keeps only the newest frame (`CameraCapture(threaded=True)`, default for live cameras; `--no-capture-thread` turns it off). The loop never waits for the driver while a frame is ready, the timestamp is taken when the frame arrives, and `frames_skipped` in `.meta.json` counts the camera frames the loop was too slow for.
- **Module 2 preview drawn after shrinking** the frame instead of drawing on the full frame and shrinking the drawing.

Live, with the defaults (30 s each, nobody in view, so MediaPipe runs its person detector every frame, the slowest case):

| Camera | Backend | Resolution | FPS mean (min-max) | Processed % | Capture ms | Inference ms | Display ms |
|---|---|---|---|---|---|---|---|
| Camera 1 | MSMF | 640x480 | 26.2 (23-30) | 87 | 3.3 | 28.8 | 4.9 |
| Camera 0 | DSHOW | 1280x720 | 10.0 (10-11) | 34 | 60.2 | 31.8 | 7.0 |
| Camera 0 | DSHOW | 640x480 | 15.0 (14-16) | 50 | 32.0 | 30.5 | 3.3 |

- **Resolution.** MediaPipe takes the same time at 1280x720 as at 640x480 (it scales the image down to its own input size), but drawing costs twice as much and camera 0 only delivers 10 FPS at 720p. 640x480 is therefore the default of `live_pipeline` and `PoseStream`.
- **Camera 0 limits itself.** On this laptop it delivers only 10 - 15 FPS through DirectShow; the loop waits 32 - 60 ms for each frame. Media Foundation, which would be faster, hangs while opening it (as it does for the C270).
- **The lite model** is not on the team laptops yet. It can be compared with `python scripts/download_pose_model.py --variant lite` and `--model module3_mediapipe_simulation/models/pose_landmarker_lite.task` on the same clip.
- The knee angle RMSE against the encoder per setting needs a run with the brace; until then the jitter figures of `analyze_camera_run.py` are the accuracy check.

### Landmark smoothing (issue #77)

MediaPipe's landmarks move by a pixel or two between frames even when the leg is still. `landmark_filter.py` smooths every landmark coordinate (x, y, z) with a **One Euro filter** before the angle is computed: an exponential smoother whose cutoff rises with the speed of the point,

```text
alpha(fc, dt) = 1 / (1 + 1 / (2 pi fc dt))
fc = min_cutoff + beta * |speed|        (speed itself smoothed at 1 Hz)
x_hat = x_hat + alpha(fc, dt) * (x - x_hat)
```

so a still point gets a 1 Hz cutoff and a moving one a much higher cutoff (little lag). `dt` is the real time between frames, so the result does not depend on the frame rate; a gap of more than 0.5 s (nobody in view) restarts the filter. The angle drawn and shown (`angle_smoothed_deg`, then `angle_filtered_deg` after the display filter) comes from the smoothed landmarks; **`angle_raw_deg` and Module 2's `knee` stay raw**, for the comparison with the encoder.

**Visibility hysteresis.** A leg becomes valid when hip, knee and ankle all reach the threshold (0.6) and stays valid until one falls below 0.4, so a score around 0.6 no longer makes the angle flicker on and off (`PoseDetector.check_visibility(..., key=...)`). When nobody is found the state is reset.

Parameters chosen on the two baseline recordings, replayed with their real frame times (`min_cutoff` 1 Hz, `beta` 2). Jitter = noise of the still run; lag = shift that best matches the raw angle during the squats:

| Angle | Still: jitter (deg) | Still: frame-to-frame RMS (deg) | Squat: lag |
|---|---|---|---|
| Raw | 0.78 | 0.93 | 0 ms |
| Smoothed landmarks | 0.40 | 0.34 | 80 ms |
| Displayed, new default (landmarks + 6 Hz low-pass) | 0.39 | 0.30 | 120 ms |
| Displayed, old default (median 5 + 3 Hz low-pass) | 0.33 | 0.23 | 200 ms |

- The jitter of the measured angle halves. The old display filter looked a little calmer only because it was designed for 30 FPS and ran at 21, which lowered its real cutoff to about 2 Hz (#78) and cost 200 ms of lag.
- Stacking filters adds lag faster than it removes jitter: landmarks + median 5 + 3 Hz reached 0.29 deg but 250 ms. The defaults are therefore `--cutoff 6 --median 1` after the landmark filter; `--landmark-min-cutoff`, `--landmark-beta` and `--no-landmark-smoothing` change it. Module 2's **Smoothing** choices are Off (raw), Light (landmarks), Medium (landmarks + 6 Hz, default) and Strong (landmarks + 3 Hz + median 5).
- The **standard deviation** of the still run hardly changes (2.22 to 2.12 deg): it is dominated by the 7 deg drift over the minute, a slow change of the landmark positions while the brightness changed (114 - 147), not by jitter. No causal filter can remove it without lagging by seconds; the exposure lock of #75 and the new recordings of #79 address it.
- `scripts/analyze_camera_run.py --angle raw|smoothed|filtered` measures any of the three columns.

### Steady angle while the leg is still

The first live tests with the landmark filter still showed a restless angle while standing still: the landmark filter removes the fast jitter, but the angle keeps wandering slowly, by about 1.7 deg within each second (up to 7.7 deg), and a number with a decimal changes on every frame. Two additions:

- **Adaptive angle filter.** After the landmark filter, the displayed angle goes through a One Euro filter of its own (`DisplaySmoother`, `--angle-min-cutoff 0.2 --angle-beta 0.05`, speed smoothed at 0.3 Hz). While the knee is still its cutoff is 0.2 Hz; as soon as the knee moves the speed term opens it. A Butterworth low-pass after it only added lag, so it is off by default (`--cutoff 0`; still available, and still following the measured FPS).
- **Steady number.** The window and the side panel print whole degrees that change only when the angle has moved by 0.8 deg or more (`SteadyReadout`). The plot, the gauge, Min / Max and the CSV keep the unrounded angle.

Both baseline recordings replayed through the pipeline (still: 5 - 59 s; squats: 15 - 55 s):

| Displayed angle | Swing within one second, still: median / worst | Number changes per second, still | Squat lag | Squat peak (raw 147.8 deg) |
|---|---|---|---|---|
| Landmarks + 6 Hz low-pass | 1.71 / 7.7 deg | every frame (1 decimal) | 120 ms | 146.7 deg |
| Landmarks + adaptive filter (new default) | 0.84 / 3.6 deg | 1.1 | 160 ms | 146.3 deg |

Module 2's **Smoothing** choices: Off (raw), Light (landmarks only: 1.8 deg / 70 ms), Medium (landmarks + adaptive, default: 0.8 deg / 120 ms), Strong (adaptive at 0.1 Hz: 0.7 deg / 160 ms). The raw angle used for the encoder comparison is never filtered.

What is left is a slow wander of a few degrees over tens of seconds (the 7 deg drift of the still baseline), which no causal filter can remove without seconds of lag. It shrinks with a bigger person in the picture (closer camera, person filling most of the frame height), a true side view and good light.

### Display filter follows the measured FPS (issue #78)

The causal Butterworth filter's coefficients depend on the sample rate. It used to be designed for the FPS the driver reports (30), but the baseline camera loop delivered 21: a 3 Hz filter then really cut at about 2.1 Hz and lagged more. Now the frame rate is measured from the frames' own timestamps over the last 30 frames (`RateMeter`; in a replay that is the recorded rate, not the processing speed) and `OnlineButterworthFilter.set_sample_rate` redesigns the filter when it differs from the design rate by more than 25 %:

- the rate is clamped to 8 - 60 Hz and the cutoff to at most 0.45 x the rate (below the Nyquist limit of 0.5 x the rate);
- the filter continues from its last output (steady state at that value), so the displayed angle does not jump;
- small FPS changes (within 25 %) leave it alone.

`live_pipeline` and Module 2's `PoseStream` share this `DisplaySmoother`, as the mobile app does (`motionPipeline.ts` `setSmoothing`, `filters.ts` `DisplaySmoother`). On the squat baseline (21 FPS) with the old settings (median 5 + 3 Hz, no landmark smoothing) the lag drops from 200 to 170 ms and the still jitter rises from 0.33 to 0.40 deg: the filter now does what its 3 Hz say. With the new defaults (landmarks + 6 Hz) the difference is within 10 ms, because 6 Hz at 21 FPS was still fast.

### Before / after (issue #79)

What changed since the baseline, on the same camera (A4Tech side camera, Media Foundation, 640x480, full model, side panel on). "Before" is the baseline of #74; "after" is the live run of #76 for the loop and the two baseline recordings replayed with their frame times through the new code for the angle.

| | Before | After | Source |
|---|---|---|---|
| FPS mean (slowest - fastest second) | 21.1 (20 - 22) | 26.2 (23 - 30) | live, 30 s |
| Camera frames processed | 70 % | 87 % | live |
| Inference ms mean / p95 | 30.4 / 33.8 | 28.8 / 37.0 | live |
| Display ms mean | 14.3 | 4.9 | live |
| Brightness range on a still scene | 114 - 147 (auto-exposure) | 158 - 160 (exposure locked at -11) | live, 30 s |
| Jitter of the raw angle, still | 0.76 deg | 0.78 deg (unchanged by design) | replay |
| Jitter of the displayed angle, still | 0.33 deg | 0.39 deg | replay |
| Lag of the displayed angle, squats | 200 ms | 120 ms | replay |
| Jitter of the angle from the smoothed landmarks, still | - | 0.40 deg | replay |
| RMSE against the encoder | not measured | not measured | needs the brace |

The displayed angle now lags 40 % less at about the same jitter, and half the jitter of the raw angle is gone before the low-pass filter (#77). The old display looked slightly calmer only because its filter was designed for 30 FPS and ran at 21 (#78).

**Frame rate to write in the report.** Not "30 FPS": the processed rate per second on the team laptop (full model, 640x480, window and side panel on) is

| Camera | Backend | FPS mean | Range (per second) |
|---|---|---|---|
| A4Tech USB2.0 PC Camera J (side camera) | Media Foundation | 26.2 | 23 - 30 |
| Laptop camera | DirectShow | 15.0 | 14 - 16 (the camera's own limit) |
| Logitech C270 | DirectShow | not measured yet (lens was covered) | - |

The filters follow the measured rate, so the smoothing behaves the same at 15 and at 30 FPS.

**Still to record.** The issue asks for the two baseline runs repeated with the new settings; they need someone in front of the camera. Same spot, light and protocol as below; the A4Tech camera is now index 2 (check with `list_cameras`), and every default (640x480, exposure lock, landmark smoothing, threaded capture) is already the new setting:

```bash
python -m module3_mediapipe_simulation.src.live_pipeline --camera 2 --duration 70 --csv recordings/camera_baseline/still_a4tech_02.csv --record recordings/camera_baseline/still_a4tech_02.mp4 --note "after #75-#78, room, light, 2.8 m"
python -m module3_mediapipe_simulation.src.live_pipeline --camera 2 --duration 70 --csv recordings/camera_baseline/squat_a4tech_02.csv --record recordings/camera_baseline/squat_a4tech_02.mp4 --note "after #75-#78, room, light, 2.8 m"

python scripts/analyze_camera_run.py recordings/camera_baseline/still_cam1_01.csv recordings/camera_baseline/still_a4tech_02.csv --from 5 --to 59 --markdown
python scripts/analyze_camera_run.py recordings/camera_baseline/still_cam1_01.csv recordings/camera_baseline/still_a4tech_02.csv --from 5 --to 59 --markdown --angle filtered
```

The RMSE against the encoder comes from a Module 2 session with the brace and the camera running together (Encoder vs camera box, "Metrics on" raw and filtered).

### Camera baseline (issue #74)

Measure first, then fix: every change for jitter, frame rate and focus (#75 - #78) is checked against these numbers. Each camera is measured on its own (`--camera 0`, `--camera 1`).

**Recording protocol.** Same room, same light and same camera position for every run; write them in `--note` (room, light, distance).

1. Mark a spot on the floor 2.5 - 3 m from the camera, with the leg in the sagittal plane.
2. Start the recording, walk to the spot and wait about 5 s. Loading the pose model takes 2 - 4 s and the first seconds are settling time; both are cut in the analysis.
3. **Still run:** stand still for 30 s or more, knee straight.
4. **Squat run:** slow squats, about 10 s down and up, at least two.
5. Stop with `q`. CSV, `.meta.json` and video share one name in `recordings/camera_baseline/`.

```bash
python -m module3_mediapipe_simulation.src.live_pipeline --camera 1 --csv recordings/camera_baseline/still_cam1_01.csv --record recordings/camera_baseline/still_cam1_01.mp4 --note "room, light, 2.8 m"
python -m module3_mediapipe_simulation.src.live_pipeline --camera 1 --csv recordings/camera_baseline/squat_cam1_01.csv --record recordings/camera_baseline/squat_cam1_01.mp4 --note "room, light, 2.8 m"

python scripts/analyze_camera_run.py recordings/camera_baseline/still_cam1_01.csv --from 5 --to 59
python scripts/analyze_camera_run.py recordings/camera_baseline/still_cam1_01.csv --from 5 --to 59 --markdown
```

What `analyze_camera_run.py` reports:

- **FPS** (mean, slowest and fastest second) and **Processed %**: the share of the camera's frames the loop processed. A loop slower than the camera skips frames evenly, which no single gap shows.
- **Inference / Display ms**: where the loop spends its time.
- **Knee noise**: RMS of the raw angle around its 0.5 s centred moving mean; the frame-to-frame jitter, valid while standing still and during slow squats.
- **Knee drift**: max - min of the one-second means; the angle wandering although the leg is still (still runs only).
- **Sharpness CV %** (std / mean of the Laplacian variance) and **brightness range**: focus hunting and auto-exposure on a still scene.

**Baseline, 18 Dec 2026** (camera 1, MSMF, 640x480, full model, side panel on, laptop CPU):

| Run | Window | FPS mean (min-max) | Processed % | Inference ms mean / p95 | Display ms mean | Valid % | Knee noise (deg) | Knee drift (deg) | Sharpness CV % | Brightness range |
|---|---|---|---|---|---|---|---|---|---|---|
| still_cam1_01 | 5 - 59 s | 21.1 (20-22) | 70 | 30.4 / 33.8 | 14.3 | 100 | 0.76 | 6.9 | 14 | 114-147 |
| squat_cam1_01 (3 squats, 0 - 149 deg) | 15 - 55 s | 21.1 (20-22) | 70 | 30.5 / 34.2 | 14.0 | 98 | 1.50 | - | 14 | 125-149 |

Sharpness and brightness of these two runs come from the recorded (compressed) video, because the CSV columns were added afterwards; later runs take them from the raw frames. Room, light and distance were not written down for these runs.

What the baseline shows:

- **The loop, not the camera, limits the frame rate.** Each frame takes about 2 ms waiting for the camera, 30 ms in MediaPipe and 14 ms drawing the overlay and the side panel; 30 % of the camera's 30 FPS is never processed (#76).
- **Jitter is small, drift is large.** While standing still the angle shakes by 0.8 deg from frame to frame, but its one-second mean wanders over 6.9 deg (1 - 8 deg). Without a reference it is not clear how much of that the leg really moved (#77).
- **Exposure and focus change on a still scene.** Brightness moves between 114 and 147 and sharpness varies by 14 % while nothing moves: auto-exposure (and possibly autofocus) is active (#75).
- **Deep flexion is tracked.** During the squats knee and ankle visibility stay around 0.9 down to 145 deg of flexion; the invalid frames of the squat run were all in the settling time before the window.
- **Camera 1 delivered 640x480** although 1280x720 was requested.

> MediaPipe 0.10.30+ no longer includes the legacy `mp.solutions.pose` API; this module uses the Tasks API, which needs the downloaded `.task` model file (git-ignored).

## Dependencies & Installation

```bash
pip install -r requirements.txt
```

| Package | Minimum Version | Description |
|---|---|---|
| `mediapipe` | $\ge 0.10.14, < 0.11$ | Pose Landmarker (BlazePose) via the Tasks API |
| `opencv-python` | $\ge 4.8.0$ | Video capture and real-time graphics rendering |
| `numpy` | $\ge 1.24.0$ | Arrays and vector arithmetic |
| `scipy` | $\ge 1.11.0$ | Tests only: reference for checking the own filter and interpolation |

---

## TODO Checklist

- [x] Implement vector angle calculation in `angle_calculator.py` (NaN on degenerate input)
- [x] Implement Butterworth filter in `angle_calculator.py` (own coefficients, difference equation and forward-backward filtering; NaN-safe)
- [x] Implement linear interpolation in `angle_calculator.py` (own two-pointer implementation)
- [x] Side panel with leg-shaped gauge, 10 s plot and session Min / Max / ROM in `side_panel.py`
- [x] Display smoothing: One Euro landmark filter + 6 Hz Butterworth that follows the measured FPS, as in Module 2's camera view (#77, #78)
- [x] Implement 2D schematic skeleton and HUD overlay in `simulation_renderer.py`
- [x] Causal online Butterworth filter for live display
- [x] OpenCV capture (camera or video file, MJPG, 1-frame buffer) in `camera_capture.py`
- [x] MediaPipe Pose Landmarker wrapper, pixel conversion and camera-facing leg selection in `pose_detector.py`
- [x] Live pipeline with overlay, FPS and CSV log in `live_pipeline.py`
- [x] Per-frame timing and visibility in the CSV, run info file, `--record`, `scripts/analyze_camera_run.py` (#74)
- [x] Record the baseline still and squat runs and fill in the baseline table (#74)
- [x] First run with a real camera and the downloaded model; confirm >= 25 FPS (about 28 FPS measured with the side panel)
- [ ] Validate angular accuracy against known reference angle templates (needs a real camera)
- [x] Ankle angle from knee - ankle - foot index (`AngleCalculator.compute_ankle_angle`)
- [ ] Validate the ankle angle against a goniometer / inclinometer (needs bench validation)
