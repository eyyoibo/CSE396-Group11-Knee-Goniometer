# Handover: State of `refactor/c-cpp-vision`

For everybody who goes on with this branch. The old programs in Python are untouched on `main`;
here everything is C, C++ and TypeScript. The branch contains the work of `refactor/c-cpp-desktop`
(stages 1 to 3) and stages 4 to 6 of both logs in this folder.

## Start

```bat
git switch refactor/c-cpp-vision
git pull
run\setup.bat              :: once per computer, needs MSYS2 in C:\msys64
run\module2_desktop.bat    :: desktop program; works without hardware (simulator)
```

After every later `git pull`: `run\build_native.bat`. All scripts: [`../../run/README.md`](../../run/README.md).

## Where things are

| You want to change | Look here |
|---|---|
| an angle, a filter, a statistic, a file format, a score | `core/` (libkg) and its test in `tests/core/` |
| the Excel or text report | `core/report/`; desktop, phone and web use it |
| the desktop window | `module2_desktop/src/app/` |
| the figures | angles: `core/src/side_pose.c`; 2D: `core/src/figure2d.c`; 3D: `module2_desktop/src/view3d/`; the body: `module2_desktop/assets/` |
| movements to copy | `core/src/movement*.c`, window: `module2_desktop/src/movement/` |
| the camera | `module3_vision/` |
| recordings on the board | [`../board_recording.md`](../board_recording.md) |
| the phone app | `module4_mobile_app/README.md` |

Why something is the way it is: [`../engineering_decisions.md`](../engineering_decisions.md).

## Not tried on real hardware

Everything below passes its tests with simulated boards, cameras and people. Nobody has done it
with the real thing yet:

- [ ] Desktop program with a real camera (MSMF and DirectShow): a person walks in, sits, squats,
      leaves; unplug the camera during a measurement
- [ ] Encoders against the camera with a real person; is the difference plausible?
- [ ] Bluetooth: connect, unplug the board, connect again
- [ ] Firmware on the board: record without a phone (BOOT button, LED), restart in between, fetch
      with the phone, delete. Delete `sdkconfig.esp32dev` once before the first build, because the
      partition table changed.
- [ ] Phone app on an Android phone: camera, 3D figure, export, large recordings
- [ ] A report opened in Microsoft Excel (only LibreOffice was tried)

## Open

- [ ] **Limits of the score.** The tolerances of `core/src/movement_score.c` are estimates. Record
      several good and bad repetitions of real people and adjust them. Movements that look alike
      while sitting are not told apart, and a lunge in which only the front leg is seen is the
      weakest case.
- [ ] **Usability test** (issue 97): two people who did not build the program.
- [ ] **Two cameras** (issues 56, 58, 68 to 73): a second camera for the other leg works with
      simulated cameras (`device/camera_set.hpp`, `kg/two_views.h`). Open: a try with two real
      ones, then calibration and triangulation (69 to 73).
- [ ] **Frame rate with a real camera** (issue 79): measure again.
- [ ] **Hypothesis 2** of the README names a Spearman correlation; no program calculates it.
- [ ] `docs/experiment_protocol.md` puts the camera at knee height and shows only the legs. The
      figure and the check of copied movements need the whole person, shoulders to feet. The team
      has to decide which of the two it wants for the experiments.
- [ ] **Calibration page** of the camera guide: empty until the team decides how to calibrate.
- [ ] **Small wishes** from the check of the desktop program: exchange movements as files; show the
      new code of a person in old recordings after it was edited (they keep the old one); disable
      Leg and Smoothing for the simulated camera, where they do nothing.
