# Test Infrastructure

Modules 1–3, the shared utilities and scripts have test suites under `tests/`,
runnable on their own and without hardware. Module 4's Jest suites are
co-located with the code they test under `module4_mobile_app/`.

```text
tests/
├── module1_hardware_encoder/      # C, compiled with gcc on the host
├── module2_interface_rmse/        # pytest
├── module3_mediapipe_simulation/  # pytest
├── core/                          # C, libkg (core/)
├── module3_vision/                # C++, camera contract and fake camera
├── golden/                        # reference outputs of the Python code, generate.py
├── support/                       # kg_test.h: CHECK macros, golden file reader
├── shared/                        # pytest (cross-module packet layer)
└── scripts/                       # pytest (analysis CLI tools)
```

Module 4 keeps its Jest suites next to the code they test, as is usual for
React Native: `module4_mobile_app/{plugins,src/**}/__tests__/`.

## Test Suites

| File | Target | Scope |
|---|---|---|
| `module1_hardware_encoder/test_packet_core.c` | Module 1 | CRC-16/CCITT-FALSE (reference vector `0x29B1`), pulse-to-angle conversion at the issue_04 bench angles, zero offset, direction and brace ratio, clamping, the 28-byte packet layout, `config.h` / `telemetry_packet.h` consistency |
| `module2_interface_rmse/test_analysis_engine.py` | Module 2 | Sliding-window RMSE / MAE, Bland-Altman bias, SD and limits of agreement, NaN masking, peak discrepancy at maximum flexion, PNG export of the figure |
| `module2_interface_rmse/test_analysis_engine_infinity.py` | Module 2 | Infinite angles count as missing in every agreement figure |
| `module2_interface_rmse/test_csv_logger.py` | Module 2 | Recording file: name, header, rows, characters a file name cannot have |
| `module2_interface_rmse/test_comparison.py` | Module 2 | Encoder history on the PC clock, linear interpolation, camera pairing, window and session statistics, peak discrepancy |
| `module2_interface_rmse/test_link_stats.py` | Module 2 | Packet rate, sequence gaps, loss percentage, device restart detection, timestamp spacing |
| `module2_interface_rmse/test_pose_retarget.py` | Module 2 | Camera landmarks to figure pose: round trip, mirrored person, hidden joints, fixed body size, smoothing |
| `module2_interface_rmse/test_stick_figure_2d.py` | Module 2 | Pure leg geometry of the 2D stick figure: leg points, knee angle from a dragged point, distance to a segment |
| `module2_interface_rmse/test_figure_panel.py` | Module 2 | 2D \| 3D switch (offscreen Qt): 2D default, buttons, hidden view not fed but catches up, camera pose and posture survive a switch, 3D button disabled without QtWebEngine |
| `module2_interface_rmse/test_figure_web_view.py` | Module 2 | What is sent to the 3D page (no browser started): bundled offline page, encoder-driven knees within 1°, rest pose, dashed camera leg, "Knees from the encoders" off, lost person, the compact JSON call in MediaPipe axes |
| `module2_interface_rmse/test_body_motion.py` | Module 2 | Camera-to-skeleton motion: visibility hysteresis, One Euro smoothing (frame-rate independent), world frame, hold then ease to rest, root and ground, hinge knee clamp 0–160°, encoder knee equals input within 1° |
| `module2_interface_rmse/test_figure3d.py` | Module 2 | Pure 3D geometry of the stick figure: leg maths, orbit camera, projection, figure parts, leg dragging on the screen (no Qt widget is shown) |
| `module2_interface_rmse/test_simulated_link.py` | Module 2 | Built-in ESP32 simulator: idle until `S`, valid packets, `Z` zeroing, and the `R` / `F` / `G` / `D` / `C` settings commands |
| `module3_mediapipe_simulation/test_angle_calculator.py` | Module 3 | 2D vector dot-product angle, degenerate geometry, ankle angle, own Butterworth coefficients and zero-phase filter against SciPy, NaN runs and short signals, own interpolation onto encoder timestamps against `np.interp`, NaN neighbours, invalid camera input |
| `module3_mediapipe_simulation/test_pose_pipeline.py` | Module 3 | Normalized-to-pixel conversion, landmark extraction, camera-facing leg selection with hysteresis, visibility screening, causal online filters, `analyze_landmarks()` with fake landmarks, `landmarks_as_tuples()`, world landmarks kept by `PoseDetector` |
| `module3_mediapipe_simulation/test_simulation_renderer.py` | Module 3 | Skeleton overlay, angle arc and HUD drawing on a synthetic frame |
| `module3_mediapipe_simulation/test_side_panel.py` | Module 3 | Leg gauge geometry and bending side, panel state (Min / Max / ROM, 10 s history, valid ratio), panel drawing, display smoothing (median + low-pass), video + panel window and keys with OpenCV's window functions faked |
| `core/test_protocol.c` | libkg | Packet decoding and encoding, stream framing, against `golden/packets.txt` and `golden/stream.txt` |
| `core/test_commands.c` | libkg | Device command builders, parser and descriptions, against `golden/commands.txt`; limits equal to `config.h`; comma locales |
| `core/test_agreement.c` | libkg | MAE, RMSE, Bland-Altman and peak discrepancy, missing and infinite values |
| `core/test_comparison.c` | libkg | Encoder history (jitter, gaps, restart, timestamp wrap), camera pairing, sliding window, full buffers |
| `core/test_link_stats.c` | libkg | Packet rate, losses, restarts, wraps; a damaged byte stream through the decoder |
| `core/test_session_csv.c` | libkg | Text of the recordings: rows, file names, small buffers, comma locales |
| `core/test_body_motion.c` | libkg | Skeleton of the 3D character: hysteresis, hold and rest, root and ground, hinge knee, broken coordinates |
| `core/test_figure.c` | libkg | Leg geometry, poses, orbit camera, leg dragging |
| `core/test_retarget.c` | libkg | Camera landmarks to figure pose, smoothing, legs outside the frame |
| `core/test_synthetic.c` | libkg | Synthetic squats: waveform, counts, packets, noise, seed |
| `tools/test_bench_grade.c` | Tools | Bench test: console lines, CSV rows, PASS / WARN / FAIL limits |
| `tools/test_bench_test.c` | Tools | The whole bench test with a simulated board, over USB and Bluetooth, good and faulty |
| `tools/test_serial_monitor.c` | Tools | The serial monitor with a simulated board: output, `--send`, lost connection |
| `tools/test_synthetic_generator.c` | Tools | The generator over TCP: rate, sequence, second client, wrong options |
| `tools/test_serial_port.c` | Tools | Choosing a port, errors; on Linux real traffic through a pseudo-terminal |
| `tools/test_options.c` | Tools | Command line options follow the rules of `argparse` |
| `core/test_one_euro.c` | libkg | One Euro filter against both Python versions (`golden/one_euro.txt`), NaN, no time step |
| `module3_vision/test_fake_pose_stream.cpp` | Module 3 | The fake camera follows the contract in `kg_vision/pose_stream.hpp` |
| `shared/test_golden_bridge.py` | Shared | The Python modules, including those that call libkg, reproduce the golden data (integers and text exactly, results of `sin()`, `exp()` and the like to 1e-9) |
| `shared/test_packet_parser.py` | Shared | 28-byte packet parsing, CRC verification, header search, malformed input rejection |
| `shared/test_packet_stream_decoder.py` | Shared | Byte-stream framing: split packets, garbage between frames, resynchronisation, error counters |
| `shared/test_synthetic_data_generator.py` | Shared | Squat waveform, angle-to-count conversion, generated packets accepted by the parser |
| `shared/test_device_commands.py` | Shared | Host-to-firmware command codec: builders, range limits, `parse()` round-trip, malformed lines |
| `scripts/test_module1_bench_test.py` | Scripts | Bench test: console lines and grades |
| `scripts/test_module1_bench_test_damaged_line.py` | Scripts | A damaged console line is no reading and does not stop the bench test |
| `scripts/test_analyze_static_holds.py` | Scripts | Static-hold detection and per-hold error statistics |

No suite needs an ESP32, a camera, a phone or the MediaPipe model file:
landmarks, packets and serial links are all synthesised. That is what lets
the whole set run in CI on every push.

## Running Tests

The `run/` scripts are the short way (they also locate the interpreter and
the compiler):

```bat
run\test_module1.bat      run\test_module3.bat      run\test_all.bat
run\test_module2.bat      run\test_module4.bat
```

The Python modules that were already moved to C load libkg, so build it first
(`run\build_native.bat`, which also runs the C and C++ tests):

```bash
cmake --preset ucrt64 && cmake --build --preset ucrt64 && ctest --preset ucrt64   # Windows
cmake --preset linux && cmake --build --preset linux && ctest --preset linux      # Linux
```

Directly, from the repository root:

```bash
pytest tests/ -v                               # every Python suite
pytest tests/module2_interface_rmse -v         # one module
pytest tests/ -k bland_altman                  # one topic
pytest tests/ --cov=shared --cov=module2_interface_rmse --cov=module3_mediapipe_simulation

# Module 1 (firmware) on the host compiler
gcc -std=c11 -Wall -Wextra -I core/include -I module1_hardware_encoder/include \
    -o build/test_packet_core \
    tests/module1_hardware_encoder/test_packet_core.c \
    core/src/packet_core.c -lm && ./build/test_packet_core

# Module 4 (mobile)
cd module4_mobile_app && npm test
```

## Testing Standards & Conventions

- Every new calculation or utility function must include both positive and
  negative/boundary test cases.
- A test must not need hardware. If it genuinely does, mark it
  `@pytest.mark.hardware` (physical ESP32 / encoder rig) or
  `@pytest.mark.camera` (capture device); both markers are registered in
  `pyproject.toml` and can be excluded with `-m "not hardware"`.
- Validate angle computation against known trigonometric vectors
  (0°, 45°, 90°, 180°).
- Keep Qt out of the logic under test: the Module 2 maths lives in
  `comparison.py`, `link_stats.py`, `analysis_engine.py` and the pure
  geometry of `figure3d.py`, all importable without a display.
- A firmware change that touches `packet_core.c`, `config.h` or
  `telemetry_packet.h` belongs with a case in the Module 1 C suite; the
  28-byte contract is also asserted from the shared Python side.
