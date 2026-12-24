# Porting Log: Camera (Module 3), Analysis Tools and Mobile (Module 4)

Progress of the move from Python to C and C++ for the parts owned by the vision
branch (`refactor/c-cpp-vision`). The desktop part is in `desktop.md`. The Python
code of `bec4aea` is the reference and stays in the repository until both branches
are finished.

## Stages

- [x] 1. MediaPipe C API trial (outside the repository)
- [ ] 2. Skeleton taken over (done), MediaPipe loader and download script (open)
- [x] 3. Camera part of libkg
- [ ] 4. Module 3 in C++ with OpenCV
- [x] 5. Analysis tools
- [ ] 6. Module 4 calculations through JNI
- [ ] 7. Hand-over

## Modules

| Python | C / C++ | Reference data (`tests/golden/vision/`) |
|---|---|---|
| `angle_calculator.py`: angles, interpolation | `core/src/angles.c` | `angles.txt` |
| `angle_calculator.py`: Butterworth, median; `landmark_filter.py`: `SteadyReadout` | `core/src/filters.c` | `filters.txt` |
| `landmark_filter.py`: `VisibilityGate`; `pose_detector.py`: leg selection | `core/src/visibility.c` | `visibility.txt` |
| `landmark_filter.py`: `LandmarkSmoother` | `core/src/landmark_filter.c` (on `one_euro.c`) | `landmark_filter.txt` |
| `camera_controls.py` | `core/src/camera_policy.c` | `camera_policy.txt` |
| `scripts/analyze_static_holds.py` | `tools/analyze_static_holds.c`, `tools/common/static_holds.c`, `holds_plot.c`, `png_canvas.c` | output compared as text |
| `scripts/analyze_camera_run.py` | `tools/analyze_camera_run.c`, `tools/common/camera_run.c`, `json_reader.c`; the video part in `module3_vision/src/video_quality.cpp` | output compared as text |

`camera_policy.txt` holds every call the Python code made on a simulated webcam (get,
set, read and clock, 19 cases). The C test replays it: the C code has to make the same
calls in the same order.

The golden files are written by `python tests/golden/generate_vision.py`. Their records
are longer than the line reader of `kg_test.h` allows, so the tests read them token by
token (`tests/core/golden_tokens.h`).

### Python tests on the C code

`tests/bridge/kg_vision_bridge.py` is a pytest plugin that replaces the insides of the
Module 3 Python modules with calls to libkg. The test files are unchanged:

    python -m pytest -p tests.bridge.kg_vision_bridge tests/module3_mediapipe_simulation

It is a plugin and not a change of the Python modules, so these stay a pure reference
and the live program keeps running without a compiled library.

### Running the tools

    analyze_static_holds measurement.csv
    analyze_camera_run run.csv

The programs are in `build/<preset>/bin`. If CMake finds OpenCV, `analyze_camera_run`
needs its libraries at run time: on Windows start it from an MSYS2 UCRT64 shell or put
`C:\msys64\ucrt64\bin` on the `PATH`.

## Tests

Module 3 tests that need OpenCV, a camera or the pose model are ported in stage 4.

| Python test | C / C++ test |
|---|---|
| `test_angle_calculator.py`: `test_own_coefficients_*` | `core/test_filters.c`: `test_design_limits`, `test_golden` (coefficients) |
| ... `test_own_zero_phase_filter_matches_scipy_filtfilt`, `test_butterworth_filter_*` | `test_zero_phase_in_place_and_short_runs`, `test_golden` (zero phase) |
| ... `test_butterworth_filter_rejects_unsupported_order` | none: the C function has no order argument |
| ... `test_straight_leg_*`, `test_right_angle_*`, `test_known_angle_*`, `test_degenerate_*` | `core/test_angles.c`: `test_known_angles` |
| ... `test_interpolation_*` | `core/test_angles.c`: `test_interpolation_rules`, `test_golden` |
| ... `TestRateTracking`, filter | `core/test_filters.c`: `test_rate_tracking`, `test_golden` (online) |
| ... `TestRateTracking`, `test_display_*` | stage 4, with the display smoother |
| `test_landmark_filter.py`: `TestOneEuroFilter` | `core/test_one_euro.c` (desktop branch) |
| ... `TestLandmarkSmoother` | `core/test_landmark_filter.c` |
| ... `TestVisibilityGate` | `core/test_visibility.c`: `test_gate_does_not_flicker`, `test_gate_groups_and_reset` |
| ... `TestSteadyReadout` | `core/test_filters.c`: `test_steady_readout` |
| ... `TestPipelineUse`, `TestAdaptiveAngleFilter`, `test_panel_prints_whole_degrees` | stage 4 |
| `test_camera_controls.py`: all driver simulations | `core/test_camera_policy.c`: `test_golden` |
| ... `test_parse_setting` | `test_setting_parse` |
| ... `test_as_dict_for_the_run_info`, `test_capture_rejects_unknown_backend` | stage 4 |
| `test_pose_pipeline.py`: `TestPixelConversion`, `TestAnkleAngle` (angle) | `core/test_angles.c`: `test_to_pixels_scales_each_axis`, `test_ankle_sign` |
| ... `TestPoseDetectorHelpers`: landmark indices, leg selection | `core/test_visibility.c`: `test_landmark_indices`, `test_side_switch_needs_margin_and_consecutive_frames`, `test_golden` |
| ... `TestOnlineFilter`, `TestMedianFilter` | `core/test_filters.c` |
| ... the rest (landmark analysis, FPS, world landmarks, backends, missing model) | stage 4 |
| `test_camera_capture.py`, `test_run_measurement.py`, `test_side_panel.py`, `test_simulation_renderer.py` | stage 4 |
| `scripts/test_analyze_static_holds.py` | `module3_vision/test_static_holds.c` |
| `scripts/test_analyze_camera_run.py` | `module3_vision/test_camera_run.c` |
| ... `test_quality_from_recorded_video` | not ported yet; the output was compared with Python on two made-up videos and three recorded runs and is the same |

## Differences from the Python code

| What | Python | C | Why |
|---|---|---|---|
| Help text and error messages of the tools | from `argparse` | written by hand, same options and exit codes | no `argparse` in C |
| Shortened options (`--max` for `--max-std`) | accepted | refused | side effect of `argparse`, not documented |
| Missing CSV file | traceback, exit code 1 | one-line message, exit code 1 | readable |
| `--plot` picture | matplotlib | own small PNG writer, same content | no plot library for one picture |
| Image quality of an old run without the CSV columns | from the video | the same, if built with OpenCV; otherwise reported as missing | the tools themselves need only libc |

No bug was found in the Python code ported so far. While comparing `pose_stream.py` with
the camera contract one was found and fixed in Python: after a camera was unplugged,
`PoseStream.read()` returned None at once, forever. It now raises an error, as
`pose_stream.hpp` asks for (`test_pose_stream_failure.py`; the C++ test comes in stage 4).

## Technical decisions

**MediaPipe.** The Python wheel 0.10.35 contains a library with a C interface
(`mediapipe/tasks/c/libmediapipe.dll`, `.so` on Linux). It is loaded at run time, so
nothing links against it. MediaPipe's own headers of that version are not valid C
(`<cstdint>`, default member values), so Module 3 gets its own C11 declaration of the
seven functions it uses. Trial with a C program against the Python API, same model:

- the layout of all structs equals the `ctypes` definitions in the wheel
- one photo, 206 frames of a squat and 106 frames of a still leg: all landmarks,
  world landmarks and visibilities are bit-identical, also for frames without a person
- a path with non-ASCII letters, a model from memory and a broken model file work
  or fail with a message, as in Python

**Media Foundation.** The MSYS2 package of OpenCV is built without the Media
Foundation backend, which the Python version tries first on Windows; DirectShow alone
would change the behaviour. OpenCV can load the backend as a plugin, so Module 3 is to
build `opencv_videoio_msmf` from OpenCV's own source of the same version.
Trial with OpenCV 5.1.0 and MSYS2 UCRT64:

- it compiles from the unchanged source with a small force-included header (MinGW's
  `_COM_SMARTPTR_TYPEDEF` does not work inside a class, and one function is missing in
  its headers); the file has to be called `opencv_videoio_msmf510_64.dll`
- OpenCV loads it, and it read all 1177 frames of a recorded run
- camera 0 of the team laptop hangs while opening with Media Foundation, in the plugin
  exactly as in Python (see the Module 3 README); with DirectShow both give 15 FPS in the
  same light. The time limit and the change to DirectShow are therefore needed in C++ too

## Third-party code

Nothing is copied into the repository.

| What | Licence | Use |
|---|---|---|
| MediaPipe 0.10.35 library and pose model | Apache 2.0 | downloaded by a script, SHA-256 checked (stage 2) |
| OpenCV 5.1 | Apache 2.0 | MSYS2 / Ubuntu package |
| OpenCV `cap_msmf.cpp` | Apache 2.0; its header says that it is based on videoInput code first published under CPOL 1.02 | plugin built from the downloaded source (stage 4) |

## Not verified

- Media Foundation plugin with a camera that Media Foundation can open (the A4Tech side
  camera was not connected).
- The camera control decisions ran only on simulated drivers in C. They have to be
  repeated on the real cameras once Module 3 exists in C++.
- Speed of the C pose detection against Python: not measured reliably yet.
- Linux: the C and C++ code was built and tested on Debian 13 (gcc 14.2, also with the
  address and undefined-behaviour sanitizers), by hand and without OpenCV. The CMake
  presets and the OpenCV part have not run on Linux yet.
- The unplugged camera was tested with a simulated driver only.
