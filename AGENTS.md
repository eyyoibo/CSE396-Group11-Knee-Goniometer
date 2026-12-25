# Agent Instructions: Knee Goniometer & Pose Estimation

Rules for AI coding assistants and for everybody else who works in this repository.

---

## 1. Repository Structure

```text
core/                       libkg: every calculation, C11, used by all programs
core/report/                kg_report: Excel and text reports, C11, with libxlsxwriter; not for the firmware
module1_hardware_encoder/   ESP32 firmware, C (ESP-IDF, PlatformIO)
module2_desktop/            desktop program, C++17 with Qt 6 Widgets, C11 where no Qt is needed
module3_vision/             camera pipeline, C++17 with OpenCV, MediaPipe through its C API
module4_mobile_app/         phone app, React Native (Expo) and TypeScript; libkg through JNI and WebAssembly
tools/                      console tools, C11
tests/                      tests of all C and C++ code, run by CTest
run/                        Windows scripts: set up, start, test
docs/                       protocols, decisions, porting notes, issues
```

The first version of Modules 2 and 3 was written in Python. It was replaced; its last state is
commit `94dfbca`. Do not add Python to the programs. The one Python file,
`module2_desktop/assets/build_character.py`, runs inside Blender and makes the 3D character.

---

## 2. Team Information & Attribution Policy

* **Project Team Members:**
  - İbrahim Halil Doğan
  - Mert Canoğlu
  - Cem Baygın
  - Cansu Bulut
  - Mertalp Ovalı
* **CRITICAL INVARIANT:** Never add yourself, automated agents, or AI tool names as an author, co-author, contributor, or copyright holder anywhere in commits, docstrings, or repository files. All contributions are credited strictly to the human project team.

---

## 3. Module Boundaries & Invariants

* **libkg (`core/`):** only the C standard library and libm. Every public name starts with `kg_`. The caller owns all memory: no hidden allocation, no global state, no locale. It is compiled for the ESP32, Windows, Linux, Android and WebAssembly. `core/report/` is a library of its own, because it allocates memory and needs libxlsxwriter.
* **One calculation, one place.** An angle, filter, statistic, file format or score that two programs need belongs in `core/`, not in a copy.
* **Packets:** the 28-byte telemetry packet (`core/include/kg/telemetry_packet.h`) and the text commands (`kg/commands.h`) are the contract between the board and the hosts. A change must reach the firmware, both programs and the tests in one pull request.
* **Module 1:** the firmware uses `core/src/packet_core.c`. Counting happens in hardware (PCNT); nothing may block the sampling task.
* **Module 2:** the serial port, the camera and exports run in threads of their own; the window never waits for them. It sees the camera only through `kg_vision/pose_stream.hpp`.
* **Module 3:** the only place with OpenCV and MediaPipe. It knows nothing about Bluetooth or windows of Module 2.
* **Module 4:** calls libkg through `modules/knee-goniometer`. After a change in `core/` rebuild the WebAssembly file (module README).
* **Personal data** stay on the device that recorded them. Names never go into file names, logs or to the board.

---

## 4. Code Standards & Language Policy

* **Language:** identifiers, comments, commit messages and documentation in **English**.
* **C:** C11, `snake_case`, header guards, packed structs only for data on the wire. Warnings are errors.
* **C++:** C++17, only where Qt or OpenCV need it. RAII, no `new` without an owner, `camelCase` methods and a trailing underscore for members.
* **TypeScript:** strict types, functional components with hooks.
* **Errors:** a function that can fail says so in its result. No silent fallback: say what does not work and what the user can do.
* **Comments:** say why, not what. Every file starts with `@file`, `@brief` and the project team.
* **Tests:** new behaviour comes with a test that needs no hardware (simulated board, fake camera). Do not loosen a test to make it pass. Never write "works" about hardware that was not tried.
* **Third-party code and models** are not committed. Fixed version, checked SHA-256, licence noted in `docs/porting/`.
* **Drafts:** complete typed signatures, comments and `TODO` notes; no code that pretends to work.

---

## 5. Build and Test

```bat
run\setup.bat          :: once per computer
run\build_native.bat   :: all C and C++ code and its tests
run\test_all.bat       :: the same and the phone app
```

Linux: `cmake --preset linux && cmake --build --preset linux && ctest --preset linux`. The preset
`linux-sanitize` finds memory errors. One module: `ctest --preset linux -L module2_desktop`.
