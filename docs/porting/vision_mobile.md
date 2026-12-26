# Porting Log: Camera (Module 3), Analysis Tools and Mobile (Module 4)

Progress of the move from Python to C and C++ for the parts owned by the vision
branch (`refactor/c-cpp-vision`). The desktop part is in `desktop.md`. The Python
code of `bec4aea` was the reference; it was removed when both parts were finished (last
state: `94dfbca`). Tables that name a Python file or test describe that state.

## Stages

- [x] 1. MediaPipe C API trial (outside the repository)
- [x] 2. Skeleton taken over, MediaPipe loader and download script
- [x] 3. Camera part of libkg
- [x] 4. Module 3 in C++ with OpenCV (open: real cameras, see "Not verified")
- [x] 5. Analysis tools
- [x] 6. Module 4 calculations through JNI (open: a phone, see "Not verified")
- [x] 7. Hand-over

## Modules

| Python | C / C++ | Reference data (`tests/golden/vision/`) |
|---|---|---|
| `angle_calculator.py`: angles | `core/src/angles.c` | `angles.txt` |
| `angle_calculator.py`: Butterworth, median; `landmark_filter.py`: `SteadyReadout` | `core/src/filters.c` | `filters.txt` |
| `landmark_filter.py`: `VisibilityGate`; `pose_detector.py`: leg selection | `core/src/visibility.c` | `visibility.txt` |
| `landmark_filter.py`: `LandmarkSmoother` | `core/src/landmark_filter.c` (on `one_euro.c`) | `landmark_filter.txt` |
| `camera_controls.py` | `core/src/camera_policy.c` | `camera_policy.txt` |
| `scripts/analyze_static_holds.py` | `tools/analyze_static_holds.c`, `tools/common/static_holds.c`, `holds_plot.c`, `png_canvas.c` | output compared as text |
| `scripts/analyze_camera_run.py` | `tools/analyze_camera_run.c`, `tools/common/camera_run.c`, `json_reader.c`; the video part in `module3_vision/src/video_quality.cpp` | output compared as text |

| `pose_detector.py`: MediaPipe | `module3_vision/src/pose_landmarker.c`, `runtime_files.c` | landmarks compared with Python |
| `live_pipeline.py`: `analyze_landmarks`, `scale_analysis` | `module3_vision/src/leg_analysis.c` | `leg_analysis.txt` |
| ... `DisplaySmoother`, `FpsMeter`, `RateMeter` | `display_smoother.c` | `display.txt` |
| ... command line | `pipeline_options.c` | - |
| ... CSV rows, run info | `run_log.c` | `run_log.txt`, `run_info_*.json` |
| ... `run`, `_process_frames`, `RecordedTimestamps` | `live_loop.cpp`, `live_pipeline.cpp`, `win32_window.c` | CSV compared with Python |
| ... `_Display`, `_draw`; `simulation_renderer.py` | `frame_view.cpp`, `overlay.cpp` | pixels compared with Python |
| `side_panel.py`: values and geometry | `panel_state.c` | `panel.txt` |
| ... drawing | `side_panel.cpp` | pixels compared with Python |
| `camera_capture.py` | `camera_capture.cpp`, `frame_quality.cpp` | - |
| `video_recorder.py` | `video_recorder.cpp` | - |
| `pose_stream.py` | `camera_pose_stream.cpp`, `pose_tracker.cpp` | samples and pixels compared with Python |

`pose_tracker.cpp` holds the steps from the picture to the smoothed angles, which
`live_pipeline.py` and `pose_stream.py` each have a copy of.

`camera_policy.txt` holds every call the Python code made on a simulated webcam (get,
set, read and clock, 19 cases). The C test replays it: the C code has to make the same
calls in the same order.

The golden files were written by `tests/golden/generate_vision.py`, which was removed with the
Python version (commit `94dfbca`). Their records
are longer than the line reader of `kg_test.h` allows, so the tests read them token by
token (`tests/core/golden_tokens.h`).

### Mobile app

`module4_mobile_app/modules/knee-goniometer` is a local Expo module. `cpp/kg_mobile.c` is
a thin layer over libkg with one call per chunk of bytes, camera frame or block of CSV
rows. On the phone it is reached through Kotlin and JNI, in the browser and in Jest as
WebAssembly.

| TypeScript | C |
|---|---|
| `protocol/crc16.ts` (removed), `packet.ts`, `PacketStreamParser.ts` | `core/src/packet_core.c`, `protocol.c` |
| `protocol/deviceCommands.ts`: building and reading a line | `core/src/commands.c` |
| `telemetry/LinkStats.ts` | `core/src/link_stats.c` |
| `comparison/agreement.ts`, `LiveComparison.ts` | `core/src/agreement.c`, `comparison.c` |
| `pose/filters.ts`, `kneeAngles.ts` (now `LegTracker.ts`) | `core/src/angles.c`, `filters.c`, `visibility.c` |
| `recording/csv.ts`: writing rows | `core/src/session_csv.c` |
| `sim/figure2d.ts` (removed) | `core/src/side_pose.c`, `figure2d.c`: the same pose and drawing as the desktop |
| `sim/retarget.ts`, `web/sim3d.ts` with three.js (removed) | `module2_desktop/src/view3d/*.c` and its shaders, as WebAssembly in the page |
| `pose/syntheticPose.ts` (removed) | `core/src/synthetic.c` |
| new: `telemetry/Zeroing.ts`, `movement/`, `recording/report.ts` | `core/src/zeroing.c`, `movement*.c`, `core/report/` |

These files keep their classes, so the screens did not change; inside they call C.
Still TypeScript:

- `web/*.ts` and `flexionAngle()` in `kneeAngles.ts`: they run in a web view, which cannot
  reach JNI. The 3D page repeats only the WebGL calls of `scene_renderer.cpp`
- what libkg has no function for: chart series, session clock, reading a CSV back,
  statistics of a recording, session names, persons, the error messages

### Python tests on the C code

While both versions existed, a pytest plugin replaced the insides of the Module 3 Python modules
with calls to libkg, and the unchanged Python tests passed on the C code. The plugin was removed
together with the Python version; both are in commit `94dfbca`.

### Building and running the camera program

    pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,opencv}
    cmake -P module3_vision/download_deps.cmake
    run\build_native.bat
    live_pipeline --camera 0 --csv run.csv

`download_deps.cmake` fetches the MediaPipe library, the pose model and, on Windows, the
source of the Media Foundation plugin into `module3_vision/runtime/` (not in Git). Every
file has a fixed version and a SHA-256; a file with another content is deleted.
Without OpenCV, `kg_vision` and `live_pipeline` are left out and everything else is built.

`kg_vision` is the library for the desktop application: `make_pose_stream()` and
`list_cameras()`. The programs need `C:\msys64\ucrt64\bin` on the `PATH`.

### Running the tools

    analyze_static_holds measurement.csv
    analyze_camera_run run.csv

The programs are in `build/<preset>/bin`. If CMake finds OpenCV, `analyze_camera_run`
needs its libraries at run time: on Windows start it from an MSYS2 UCRT64 shell or put
`C:\msys64\ucrt64\bin` on the `PATH`.

## Tests

| Python test | C / C++ test |
|---|---|
| `test_angle_calculator.py`: `test_own_coefficients_*` | `core/test_filters.c`: `test_design_limits`, `test_golden` (coefficients) |
| ... `test_butterworth_filter_*`, `test_own_zero_phase_filter_matches_scipy_filtfilt` | `test_golden` (online); the zero-phase filter was removed later, no program used it |
| ... `test_butterworth_filter_rejects_unsupported_order` | none: the C function has no order argument |
| ... `test_straight_leg_*`, `test_right_angle_*`, `test_known_angle_*`, `test_degenerate_*` | `core/test_angles.c`: `test_known_angles` |
| ... `test_interpolation_*` | removed later, no program used it; the interpolation in use is tested in `core/test_comparison.c` |
| ... `TestRateTracking`, filter | `core/test_filters.c`: `test_rate_tracking`, `test_golden` (online) |
| ... `TestRateTracking`, `test_display_*` | `module3_vision/test_display_smoother.c`: `test_golden` |
| `test_landmark_filter.py`: `TestOneEuroFilter` | `core/test_one_euro.c` (desktop branch) |
| ... `TestLandmarkSmoother` | `core/test_landmark_filter.c` |
| ... `TestVisibilityGate` | `core/test_visibility.c`: `test_gate_does_not_flicker`, `test_gate_groups_and_reset` |
| ... `TestSteadyReadout` | `core/test_filters.c`: `test_steady_readout` |
| ... `TestPipelineUse` | `test_leg_analysis.c`: `test_golden`, `test_returning_person_needs_the_threshold_again` |
| ... `TestAdaptiveAngleFilter` | `test_display_smoother.c`: `test_movement_is_followed`, `test_gap_restarts_the_angle_filter`, `test_golden` |
| ... `test_panel_prints_whole_degrees` | `test_drawing.cpp`: `test_whole_degrees_do_not_flicker` |
| `test_camera_controls.py`: all driver simulations | `core/test_camera_policy.c`: `test_golden` |
| ... `test_parse_setting` | `test_setting_parse` |
| ... `test_as_dict_for_the_run_info` | `test_run_log.c`: `test_run_info` |
| ... `test_capture_rejects_unknown_backend` | `test_camera_capture.cpp`: `test_bad_options` |
| `test_pose_pipeline.py`: `TestPixelConversion`, `TestAnkleAngle` (angle) | `core/test_angles.c`: `test_to_pixels_scales_each_axis`, `test_ankle_sign` |
| ... `TestPoseDetectorHelpers`: landmark indices, leg selection | `core/test_visibility.c`: `test_landmark_indices`, `test_side_switch_needs_margin_and_consecutive_frames`, `test_golden` |
| ... `TestOnlineFilter`, `TestMedianFilter` | `core/test_filters.c` |
| ... `TestAnalyzeLandmarks`, `test_analyze_landmarks_reports_ankle`, `test_hidden_foot_*` | `test_leg_analysis.c` |
| ... `test_fps_meter` | `test_display_smoother.c`: `test_rate_meter` |
| ... `test_missing_model_gives_clear_error` | `test_pose_landmarker.c`; `test_live_loop.cpp`: `test_errors_of_open` |
| ... landmark tuples, world landmarks | `test_live_loop.cpp`: `test_stream_sample_and_preview`, `test_nobody_in_the_picture` |
| ... `test_missing_depth_and_visibility_become_zero` | none: the C structs always have these fields |
| ... `TestCaptureBackends`, `TestProbeBrightness` | `test_camera_capture.cpp` |
| `test_camera_capture.py` | `test_camera_capture.cpp` |
| `test_pose_stream_failure.py` | `test_live_loop.cpp`: `test_unplugged_camera_is_reported`, `test_short_dropout_is_survived`, `test_end_of_a_video_is_not_an_error` |
| `test_run_measurement.py`: CSV row, run info, options, CSV times | `test_run_log.c` |
| ... frame loop, Ctrl+C, hint, replay, recorder | `test_live_loop.cpp` |
| ... `test_frame_quality_sees_blur_and_brightness` | `test_camera_capture.cpp`: `test_quality_sees_blur_and_brightness` |
| `test_side_panel.py`: geometry, `TestPanelState` | `test_panel_state.c` |
| ... `TestDisplaySmoother` | `test_display_smoother.c` |
| ... `TestRenderPanel`, plot line, `TestLiveWindow` | `test_drawing.cpp` |
| `test_simulation_renderer.py` | `test_drawing.cpp`: `test_arc` |
| `scripts/test_analyze_static_holds.py` | `module3_vision/test_static_holds.c` |
| `scripts/test_analyze_camera_run.py` | `module3_vision/test_camera_run.c` |
| ... `test_quality_from_recorded_video` | `module3_vision/test_live_loop.cpp`: `test_recorder`; the output was also compared with Python on two made-up videos and three recorded runs and is the same |

| Mobile test (`module4_mobile_app/src`) | Now |
|---|---|
| packets, stream parser, commands, link health, pairing, agreement, CSV | the same Jest tests, which run the C code |
| `crc16.test.ts` | `module1_hardware_encoder/test_packet_core.c`: reference vector, empty input, single bit |
| `packet.test.ts`: the reason a packet is refused | `core/test_protocol.c`: `test_each_defect_has_its_own_status` |
| `pose.test.ts`: filter coefficients, limits, constant input, gaps, median | `core/test_filters.c`: `test_design_limits`, `test_constant_input_is_unchanged`, `test_nan_passes_and_resets_after_the_gap`, `test_median`, `test_golden` |
| `pose.test.ts`: sign of the ankle angle | `core/test_angles.c`: `test_ankle_sign` |
| ... leg selection, visibility, smoothing | `pose.test.ts` on `LegTracker`, which runs the C code |
| new | `bridge.test.js`: the C, JNI, Kotlin and TypeScript lists of functions agree; `android/check/JniCheck.kt`: calls every function from a JVM (in `mobile-apk.yml`) |

## Differences from the Python code

| What | Python | C | Why |
|---|---|---|---|
| Help text and error messages of the tools | from `argparse` | written by hand, same options and exit codes | no `argparse` in C |
| Shortened options (`--max` for `--max-std`) | accepted | refused | side effect of `argparse`, not documented |
| Missing CSV file | traceback, exit code 1 | one-line message, exit code 1 | readable |
| `--plot` picture | matplotlib | own small PNG writer, same content | no plot library for one picture |
| Image quality of an old run without the CSV columns | from the video | the same, if built with OpenCV; otherwise reported as missing | the tools themselves need only libc |
| `versions` in the run info | python, opencv, mediapipe, platform | program, opencv, mediapipe, platform | there is no Python |
| Live window on Windows | OpenCV's | own small Win32 window, opens at the size of the picture | MSYS2's OpenCV has a Qt window whose event loop took 15 ms per frame |
| Camera driver that does not return when the stream is closed | the program goes on after 2 s and uses the camera from two threads | goes on after 2 s; the camera is released when the driver returns | no access from two threads |
| `PoseStream` with a wrong setting | `ValueError` | `std::runtime_error` | what `pose_stream.hpp` promises |

### Mobile app

| What | TypeScript | C | Why |
|---|---|---|---|
| CSV value exactly between two decimals (`0.0625`) | `0.063` | `0.062` | rounding of the C library, see `desktop.md` |
| Angle between two packets | from milliseconds since 1970 | from a nearer origin | up to 1e-5 degrees apart; the old one lost digits |
| Pair of a camera frame and the newest packet | - | may come one packet later | the same pair; the old times were rounded to 0.0002 ms |
| Camera samples that wait for a packet | no limit | 256, then new ones are refused | no hidden allocation |
| Link health after a change of the data source | that of the old source until connecting | empty at once | the state belongs to the new parser |
| 2D and 3D figure | own geometry, a character that could be turned freely | those of the desktop program, from the side or from the front | one calculation, one place |
| Zero | sent when the button was held for a second | sent only while both knees keep still, then checked | a moving knee gave a wrong zero |
| Start | began a recording too | only the stream; Record is a button of its own | as on the desktop |
| App in the background | a recording went on as long as the system let it | ended and saved | nothing is lost if the system stops the app |
| Expo Go | ran the app with the mock ESP32 | cannot run it | it has no way to load C code. Use the APK, a development build or `npx expo start --web` |

One bug was found in the app and fixed in its own commit: the live Bland-Altman plot kept
showing the pairs of the moment it was opened.

No bug was found in the Python code of the first stages. While comparing `pose_stream.py` with
the camera contract one was found and fixed in Python: after a camera was unplugged,
`PoseStream.read()` returned None at once, forever. It now raises an error, as
`pose_stream.hpp` asks for.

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
would change the behaviour. OpenCV can load the backend as a plugin, so Module 3 builds
`opencv_videoio_msmf` from OpenCV's own source of the same version.
Trial with OpenCV 5.1.0 and MSYS2 UCRT64:

- it compiles from the unchanged source with a small force-included header (MinGW's
  `_COM_SMARTPTR_TYPEDEF` does not work inside a class, and one function is missing in
  its headers); the file has to be called `opencv_videoio_msmf510_64.dll`
- OpenCV loads it, and it read all 1177 frames of a recorded run
- camera 0 of the team laptop hangs while opening with Media Foundation, in the plugin
  exactly as in Python (see the Module 3 README); with DirectShow both give 15 FPS in the
  same light. The time limit and the change to DirectShow are therefore needed in C++ too

**Mobile: WebAssembly for the tests.** Jest has to run the real C code. A Node add-on needs a
C compiler on every computer and would not help the browser version. WebAssembly runs in
both, and its compiler comes from npm (`@yowasp/clang`, pinned), so `npm install` is still
the only step. The price is a development dependency of about 100 MB; nothing of it gets
into the app.

**Mobile: memory.** The state of a C object is a `Float64Array` of JavaScript. On the phone C
works in that memory directly. There is nothing to free, and libkg needs no `malloc`.

## Comparison of stage 6 with TypeScript

One run of the old TypeScript files next to the C code, on random data (not in the
repository, because the old files are gone):

| What | Result |
|---|---|
| 3 streams of 20 000 packets with damaged, missing and noise bytes, in random chunks, once with a restart of the board | the same packets, counters and link health |
| 3 x about 8 300 camera and encoder pairs | the same times, legs and camera angles; encoder angles within 1e-5 degrees, session statistics within 1e-7 |
| 19 200 camera frames, 4 smoothing levels, 4 frame rates | side and validity the same, angles within 1e-10 degrees |
| 300 agreement statistics, 3 000 built and 34 read commands | the same |
| 5 000 CSV rows | the same text except values exactly between two decimals |

## Comparison of stage 4 with Python

Same computer, OpenCV 5.1.0 and MediaPipe 0.10.35 in both:

| What | Result |
|---|---|
| `live_pipeline` on `squat_cam1_01.mp4` with its recorded times, 1177 frames | every CSV column except the timings is identical text; run info identical except `versions` |
| Window picture (overlay, hint, side panel), 3 sizes x 120 made-up frames | no pixel differs |
| `PoseStream` on 3 x 60 frames of two recordings, once rotated by 90 degrees | landmarks and raw angles bit-identical, smoothed angles within 6e-14 degrees; preview identical outside the box with the frame rate |
| Speed, 6 runs of 24 s in turns, quiet computer | C++ 33.3 to 34.3 FPS (median of a run), pose detection 28.0 to 28.9 ms; Python 32.4 to 32.7 FPS, 28.7 to 28.9 ms. The detection is the same compiled library in both and takes most of the time |
| Live camera 0 (`--rotate 180 --no-display`, 12 s) | Media Foundation hangs, DirectShow opens it after the time limit, 15 FPS, the program ends normally. The lens was dark, so exposure and white balance were not locked |

## Third-party code

Nothing is copied into the repository.

| What | Licence | Use |
|---|---|---|
| MediaPipe 0.10.35 library and pose model | Apache 2.0 | downloaded by a script, SHA-256 checked (stage 2) |
| OpenCV 5.1 | Apache 2.0 | MSYS2 / Ubuntu package |
| OpenCV `cap_msmf.cpp` | Apache 2.0; its header says that it is based on videoInput code first published under CPOL 1.02 | plugin built from the downloaded source (stage 4) |
| `@yowasp/clang` 22 (npm) | ISC, contains LLVM (Apache 2.0 with LLVM exceptions) | compiles libkg to WebAssembly for Jest and the browser; development only (stage 6) |

## Not verified

- Media Foundation plugin with a camera that Media Foundation can open (the A4Tech side
  camera was not connected).
- The camera control decisions ran in C only on simulated drivers and on a dark picture of
  camera 0. They have to be repeated on the real cameras.
- Linux: the C and C++ code was built and tested on Debian 13 (gcc 14.2, also with the
  address and undefined-behaviour sanitizers), by hand and without OpenCV. The CMake
  presets run in CI, without OpenCV. The OpenCV part has not been built on Linux, nor with
  OpenCV 4.6, the version of Ubuntu 24.04.
- The unplugged camera was tested with a simulated driver only.
- The mobile app with the C library on a phone, and with the ESP32 over Bluetooth. CI built the
  APK (both processor types contain `libkgmobile.so`) and called every C function from a JVM
  on a computer; the browser version was tried with the simulator and the simulated camera.
  `KneeGoniometerModule.kt`, which receives the arrays from JavaScript, has only been compiled.
- New in the app and tried only in the browser: 3D figure (its speed on a phone is unknown),
  movements, persons, zeroing, reports. The share sheet, the file picker, the module that keeps
  the screen on and the end of a recording in the background exist only on a phone. They compile
  into the APK, and every C function was called from a JVM (`scripts/check-jni.sh`); nobody has
  used them on a phone yet.

### To test by hand

1. `live_pipeline --camera 0 --rotate 180 --csv a.csv`, lens uncovered: the angle follows
   the knee and stays still when the leg does; the terminal says "exposure locked".
2. The same with the A4Tech camera: the terminal says "via MSMF", 25 to 30 FPS.
3. Pull the camera's plug during a run: the program ends within a few seconds and the CSV
   is complete.
4. `--record a.mp4`, then `--video a.mp4 --timestamps a.csv`: no warning at the end.
5. Desktop application with the encoders and a camera at once: both angles follow the knee
   and the error values are plausible.
6. APK on the phone with the simulator: Dashboard, Camera (simulated and real), 2D and 3D,
   a recording and its export.
7. The same with the ESP32 over Bluetooth: connect, Zero, Start, Pause, the line commands
   (`R`, `F`, `G`, `D`, `C`), no lost packets while the phone is near.
