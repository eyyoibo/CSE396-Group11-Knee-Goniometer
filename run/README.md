# `run/` — Launch and Test Scripts

Windows batch files (`.bat`) that start each module on its own and run each
module's own test suite. Double-click them in Explorer, or run them from a
terminal opened at the repository root. Every script resolves the repository
root from its own location, so the working directory does not matter.

`.bat` is deliberate: it is the only script format Windows runs on a
double-click with no execution-policy prompt (PowerShell `.ps1` files are
blocked by default). Each script is a thin wrapper, so the equivalent manual
command is always printed in its header comment.

## One-time setup

```bat
run\setup.bat
```

Creates `.venv\` in the repository root, installs the Module 2 and Module 3
Python packages plus `pytest` / `flake8`, and downloads the MediaPipe pose
model. Every other script prefers that `.venv`, falling back to the system
Python only if it is absent.

```bat
run\build_native.bat
```

Builds the C / C++ part with CMake and runs its tests. Needed once, and again
after a pull that changes `core/`: the Python modules that were already moved to
C load `build\ucrt64\bin\libkg.dll`. Needs MSYS2 in `C:\msys64`; in its UCRT64
shell: `pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}`.

## Running a module

| Script | Module | What starts |
|---|---|---|
| `module1_monitor.bat` | 1 | ESP32 serial console: counts and angles at 5 Hz over USB. Uses `pio device monitor` when PlatformIO is installed, otherwise `scripts/serial_monitor.py` (pyserial). |
| `module1_bench_test.bat` | 1 | Guided hardware test over the USB console: link, noise, direction, one full turn = 20 000 counts, return to a mark, cable wiggle, crosstalk; PASS / WARN / FAIL summary. `--port COM7 --side both`, or over Bluetooth with `--bluetooth COM6` (also grades packet rate, loss and CRC errors) |
| `module1_build.bat` | 1 | Compiles the firmware (`pio run`); `module1_build.bat upload` also flashes it. Needs PlatformIO. |
| `module2_desktop.bat` | 2 | PyQt6 dashboard: Bluetooth telemetry, camera pipeline, live MAE/RMSE/Bland–Altman, stick figure, CSV recording, device settings. |
| `module3_camera.bat` | 3 | Standalone camera window: skeleton overlay, knee angle arc, HUD, measured-leg indicator. Extra arguments go to the pipeline (`--camera 1`, `--video file.mp4`, `--csv out.csv`). |
| `module4_mobile.bat` | 4 | Expo dev server for the React Native app (`npm install` on first run). |
| `demo_all.bat` | all | Opens modules 1–3 each in its own window; `demo_all.bat mobile` adds Module 4. |

Only one program can hold a camera at a time. When `module3_camera.bat` has
it, set Module 2's camera source to **Simulated (encoder + noise)**, or close
the Module 3 window first.

None of these need hardware to start:

* Module 2 runs fully with port **Simulator (no hardware)** and the simulated
  camera source.
* Module 3 can analyse a recorded video with `--video`.
* Module 4 has a mock data source in its Settings screen.

## Testing a module

| Script | Module | Toolchain | Covers |
|---|---|---|---|
| `test_module1.bat` | 1 | gcc (MSYS2 / MinGW) | Compiles `packet_core.c` on the host and checks CRC-16, pulse-to-angle conversion, the 28-byte packet and the `config.h` constants. No ESP32. |
| `test_module2.bat` | 2 | Python + pytest | RMSE/MAE/Bland–Altman engine, encoder–camera pairing and interpolation, link statistics, stick-figure geometry, the built-in ESP32 simulator and its settings commands. |
| `test_module3.bat` | 3 | Python + pytest | Vector angle maths, ankle angle, Butterworth and median filters, pixel conversion, camera-facing leg selection, visibility screening, overlay renderer. Landmarks are faked: no camera, no model. |
| `test_module4.bat` | 4 | Node + Jest | TypeScript packet parser and CRC, Bluetooth service, permissions, gauge geometry, recording and CSV export, every screen. |
| `test_all.bat` | all | — | Runs all of the above plus the shared packet tests, then prints a summary table. A module whose toolchain is missing is reported as SKIPPED, not FAILED. |

Extra arguments are forwarded, so `run\test_module2.bat -k rmse` and
`run\test_module4.bat --coverage` work.

The Module 1–3, shared and script test sources live in [`../tests/`](../tests/).
Module 4's Jest tests are co-located under
`../module4_mobile_app/{plugins,src/**}/__tests__/`;
see [`../tests/README.md`](../tests/README.md) for the suite layout.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `LibkgError: libkg.dll not found` or `it is out of date` | Run `run\build_native.bat`. |
| `[ERROR] No Python found` | Install Python 3.12+ with "Add python.exe to PATH", then `run\setup.bat`. |
| The app exits straight away with a missing-package error | The `.venv` is incomplete: run `run\setup.bat` again. |
| `MediaPipe ... no matching distribution` during setup | MediaPipe has no wheel for that Python version. Delete `.venv` and re-run `setup.bat` from a Python 3.12 install. Modules 1, 2 and 4 are unaffected. |
| Module 3 exits with code 2 | The pose model is missing: `.venv\Scripts\python scripts\download_pose_model.py`. |
| "Could not open camera" / no camera listed | Another application holds it (Zoom, Teams, Camera). Close it, then press **Rescan** in Module 2. |
| `[ERROR] No C compiler found` | Install MSYS2 and `pacman -S mingw-w64-ucrt-x86_64-gcc`, or add any recent gcc to PATH. |
| `module1_monitor.bat` finds no port | The ESP32 must be connected over USB, not only powered. `run\module1_monitor.bat --list` lists the ports. |

## Linux / macOS

There are no shell equivalents yet; the commands are one-liners from the
repository root:

```bash
python -m module2_interface_rmse.src.main_window                   # Module 2
python -m module3_mediapipe_simulation.src.live_pipeline --camera 0  # Module 3
pytest tests/module2_interface_rmse -v                            # Module 2 tests
gcc -I core/include -I module1_hardware_encoder/include -o /tmp/t \
    tests/module1_hardware_encoder/test_packet_core.c \
    core/src/packet_core.c -lm && /tmp/t      # Module 1 tests
```
