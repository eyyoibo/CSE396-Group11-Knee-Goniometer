# Start and test scripts (Windows)

Double-click a script or run it in a terminal; the current folder does not matter. They are batch
files because Windows runs those without asking.

## Once per computer

1. Install [MSYS2](https://www.msys2.org) into `C:\msys64`.
2. Run `run\setup.bat`. It installs the compiler, CMake, OpenCV, Qt and libxlsxwriter, downloads
   MediaPipe and the pose model with their checksums, builds everything and runs the tests. If
   Node.js is installed, it also gets the packages of the phone app.

After a `git pull` run `run\build_native.bat`.

## Programs

| Script | What starts |
|---|---|
| `module2_desktop.bat` | The desktop program. Without hardware choose the simulated board and the simulated camera. |
| `module3_camera.bat` | The camera window alone. `--camera 1`, `--video file.mp4`, `--csv out.csv`; all options: `--help` |
| `module1_monitor.bat` | The text output of the ESP32 over USB; `--list` shows the ports |
| `module1_bench_test.bat` | The guided test of the encoders: link, noise, direction, one full turn, return to a mark, crosstalk. `--port COM7 --side both`, or `--bluetooth COM6` |
| `module1_build.bat` | Compiles the firmware; `module1_build.bat upload` also writes it to the board. Needs PlatformIO. |
| `module4_mobile.bat` | The development server of the phone app |
| `demo_all.bat` | Desktop program and serial monitor; `demo_all.bat mobile` adds the phone app |

A camera belongs to one program at a time: close `module3_camera.bat` before you start the camera
in the desktop program.

## Tests

| Script | What is tested |
|---|---|
| `build_native.bat` | Builds the C and C++ code and runs all its tests; `notest` only builds |
| `test_module1.bat` | Calculations of the firmware, libkg and the console tools |
| `test_module2.bat` | Desktop program |
| `test_module3.bat` | Camera pipeline |
| `test_module4.bat` | Phone app (Jest) |
| `test_all.bat` | Everything |

What each test covers: [`../tests/README.md`](../tests/README.md).

## If something does not work

| What you see | What to do |
|---|---|
| `MSYS2 is missing` or `CMake of MSYS2 is missing` | Install MSYS2 into `C:\msys64`, then run `run\setup.bat`. |
| The build stops at Qt, OpenCV or xlsxwriter | Run `run\setup.bat` again; it installs what is missing. |
| The program says that the pose model or MediaPipe is missing | Run `run\setup.bat` again, or only `cmake -P module3_vision/download_deps.cmake`. |
| The camera does not open | Another program uses it (Zoom, Teams, the Camera app). Close that one and search again. |
| No port is found | Connect the ESP32 with a USB cable that carries data, not only power. |

On Linux use the presets shown in [`../tests/README.md`](../tests/README.md); the programs are in
`build/linux/bin`.
