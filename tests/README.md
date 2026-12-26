# Tests

All C and C++ code is tested here and run by CTest. No test needs a board, a camera, a phone or
the pose model: packets, serial links, cameras and landmarks are made up, so the whole set runs
in CI on every push. The tests of the phone app stand next to the code they test
(`module4_mobile_app/{plugins,src/**}/__tests__/`) and run with Jest.

```text
tests/
├── core/                      libkg
├── module1_hardware_encoder/  calculations of the firmware, on the computer
├── module2_desktop/           desktop program, with a simulated board and camera
├── module3_vision/            camera pipeline, with fake cameras and a fake pose detection
├── report/                    reports as text and Excel workbook (core/report)
├── tools/                     console tools
├── golden/                    reference data, see below
└── support/                   kg_test.h (CHECK macros, golden file reader), lsan.supp
```

## Running

```bat
run\build_native.bat      :: build, then every C and C++ test
run\test_module2.bat      :: one module; test_module1.bat, test_module3.bat, test_module4.bat
run\test_all.bat          :: C, C++ and the phone app
```

```bash
cmake --preset linux && cmake --build --preset linux && ctest --preset linux
ctest --preset linux -L module2_desktop       # one folder
ctest --preset linux -R movement              # one topic
cmake --preset linux-sanitize && cmake --build --preset linux-sanitize && ctest --preset linux-sanitize
```

`test_app_window` and `test_app_dialogs` save pictures of the windows into the folder named by the
environment variable `KG_TEST_PICTURES`. Look at them after a change of the layout.

## The suites

| File | What it tests |
|---|---|
| `core/test_agreement.c` | kg/agreement.h against the Python reference and by hand. |
| `core/test_angles.c` | kg/angles.h: known angles and the golden data of the Python reference. |
| `core/test_board_log.c` | Storage of the board recordings on a simulated flash: power cuts at every byte, full memory, wear, damaged sectors, deletion. |
| `core/test_board_log_transfer.c` | Transfer of board recordings: frames next to live packets, a link that loses, repeats and damages frames or breaks, two phones, deletion, fuzzing. |
| `core/test_camera_policy.c` | kg/camera_policy.h. |
| `core/test_commands.c` | kg/commands.h against the Python reference and by hand. |
| `core/test_comparison.c` | kg/comparison.h against the Python reference and by hand. |
| `core/test_figure2d.c` | The 2D figure: geometry, synthetic person, calm movement. |
| `core/test_filters.c` | kg/filters.h: filter behaviour and the golden data of the Python reference. |
| `core/test_landmark_filter.c` | kg/landmark_filter.h: smoothing, restarts and the golden data of the Python reference. |
| `core/test_link_stats.c` | kg/link_stats.h against the Python reference, by hand, and behind the stream decoder with lost and corrupt packets. |
| `core/test_movement_build.c` | kg_movement_build(): a template from a recording. |
| `core/test_movement_file.c` | The .kgmove file: round trip, strictness, damaged and hostile files. |
| `core/test_movement_score.c` | The score: good and bad repetitions, other movements with the same knee angles, camera trouble, poses and single movements. |
| `core/test_one_euro.c` | kg/one_euro.h against both Python filters it replaces, and by hand. |
| `core/test_protocol.c` | kg/protocol.h against the Python reference and by hand. |
| `core/test_session_csv.c` | kg/session_csv.h against the Python reference and by hand. |
| `core/test_session_summary.c` | kg/session_summary.h: reading recordings back and their summary. |
| `core/test_side_pose.c` | The side pose with a synthetic person of known angles. |
| `core/test_synthetic.c` | Synthetic squats against the original generator, and their noise. |
| `core/test_visibility.c` | kg/visibility.h: leg selection, visibility hysteresis and the golden data of the Python reference. |
| `core/test_zeroing.c` | kg/zeroing.h: the zero is taken only while both knees keep still, and checked afterwards. |
| `module1_hardware_encoder/test_packet_core.c` | packet_core.c: CRC, counts to angles, the 28 bytes, agreement with config.h. |
| `module2_desktop/test_app_dialogs.cpp` | The dialogs around a measurement: a person is measured, found again in People and Recordings, and exported with and without the name. |
| `module2_desktop/test_app_states.cpp` | The main window when something is missing: a silent or paused board, a camera that dies or stands still, a zero that is interrupted. |
| `module2_desktop/test_app_window.cpp` | The main window with the simulated board and one or two cameras: a complete measurement, a lost person, the figure from the side and the front, and the layout at the sizes of usual screens. |
| `core/test_two_views.c` | kg/two_views.h: a leg from a second camera, turned into the view of the first one, from all directions. |
| `module2_desktop/test_device_board.c` | The simulated board: settings, zeroing and packets, with a clock that needs no waiting. |
| `module2_desktop/test_device_camera.cpp` | The camera thread with fake cameras, two cameras that share the legs, the scanner and the simulated camera. |
| `module2_desktop/test_device_link.cpp` | The device link with the simulator and with links that are slow, broken or stalled. |
| `module2_desktop/test_figure_widget.cpp` | The 2D figure widget. Pictures are saved in the folder given as the first argument. |
| `module2_desktop/test_movement_store.cpp` | The files with the movements. |
| `module2_desktop/test_movement_window.cpp` | Drives the movement window with a synthetic person through all its pages. |
| `module2_desktop/test_plot_painter.cpp` | The chart painter: ticks, ranges, gaps, long series and all sizes. |
| `module2_desktop/test_plot_widget.cpp` | The live chart: calm axis, value box, no work while hidden, and the time of one repaint. |
| `module2_desktop/test_session_export.cpp` | Session/exporter.hpp: CSV copy, text report, workbook and pictures. |
| `module2_desktop/test_session_profiles.cpp` | Session/profile_store.hpp: saving, checking, damaged files, deletion. |
| `module2_desktop/test_session_recorder.cpp` | Session/recorder.hpp and session/session_store.hpp: recording, crash, full disk, metadata, old recordings, list and deletion. |
| `module2_desktop/test_view3d_model.c` | The character file reader, mostly with damaged files. |
| `module2_desktop/test_view3d_rig.c` | The posing, the side camera and the places of the labels. |
| `module2_desktop/test_view3d_widget.cpp` | The 3D figure as a widget: pictures, labels, broken files. |
| `module3_vision/test_camera_capture.cpp` | Opening, reading and probing of cameras with fake drivers. |
| `module3_vision/test_camera_run.c` | The camera run analysis and the JSON reader. Writes its files to the current directory and removes them. |
| `module3_vision/test_display_smoother.c` | The displayed angle's smoothing and the rate meters. |
| `module3_vision/test_drawing.cpp` | Overlay, side panel and the picture of the live window. |
| `module3_vision/test_fake_pose_stream.cpp` | The fake camera keeps the promises of kg_vision/pose_stream.hpp. |
| `module3_vision/test_leg_analysis.c` | The angles of one frame. |
| `module3_vision/test_live_loop.cpp` | The live pipeline and PoseStream with a fake camera and a fake pose detection. |
| `module3_vision/test_panel_state.c` | The side panel's values and leg geometry. |
| `module3_vision/test_pose_landmarker.c` | The MediaPipe loader. |
| `module3_vision/test_run_log.c` | The command line, the run CSV and the run info. |
| `module3_vision/test_static_holds.c` | The static-hold analysis. Writes its files to the current directory and removes them. |
| `report/test_csv_report.c` | From the text of a recording to the bytes of the report, unusual and damaged input. |
| `tools/test_bench_grade.c` | Console lines, CSV rows and grades against the original bench test. |
| `tools/test_bench_test.c` | The whole bench test with a simulated board, over USB and Bluetooth. |
| `tools/test_options.c` | Command line options: the rules of argparse the tools rely on. |
| `tools/test_serial_monitor.c` | The serial monitor with a simulated board. |
| `tools/test_serial_port.c` | Serial ports: choosing one, errors, and on Linux and macOS real traffic through a pseudo-terminal. Windows has no such pair without a driver. |
| `tools/test_synthetic_generator.c` | The generator over a real TCP connection. |

## Golden data

The first version of the programs was written in Python. `golden/` holds what it calculated, as
text with every digit of the numbers. The C code has to give the same results: integers and text
exactly, floating point numbers within the limit written in each test. The generators needed the
Python code and were removed with it; they are in commit `94dfbca`. The files are therefore fixed:
if a calculation is changed on purpose, replace the comparison by a test with known values and
say so in the pull request.

## Rules

- New behaviour comes with a test of the normal case, the limits and wrong input.
- Check angles against known triangles (0, 45, 90 and 180 degrees).
- Keep Qt and OpenCV out of calculations, so that these can be tested without them.
- A change of `packet_core.c`, `config.h` or `telemetry_packet.h` needs a case in
  `module1_hardware_encoder/`.
- Do not loosen, skip or delete a test to make it pass.
- What needs hardware is not tested here. List it as a test by hand in the pull request.
