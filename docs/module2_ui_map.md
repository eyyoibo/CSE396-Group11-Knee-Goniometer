# Module 2: Map of the Interface

Where every control of the first (Python) window went when the desktop program was
rewritten in C++ (issues 93 to 97). Nothing was removed.

Frequency: **always** = during every measurement, **sometimes** = now and then,
**set-up** = once per computer, brace or camera.

## Layout

```text
+--------------------------------------------------------------------------------+
| Person [v] Task [SQUAT]  People Recordings Movements Guide | Camera Device ...  |
+-------------+-------------------------------+----------------------+------------+
| Left  Right | [2D | 3D]      [Side | Front] |  Camera picture      | Panel, one |
|  0.0   0.0  |                               |                      | at a time: |
| Encoder vs  |                               |                      | Camera,    |
| camera      |                               |                      | Device,    |
+-------------+-------------------------------+----------------------+ Analysis   |
| Angles | Difference | Ankle | Counts | Speed | Bland-Altman  Large | (closed at |
|                                                                    | the start) |
+--------------------------------------------------------------------+------------+
| [port v] Connect | Start S | Pause P | Zero Z | Camera C |          Record R     |
+--------------------------------------------------------------------------------+
| messages                                   link, camera, recording, person      |
+--------------------------------------------------------------------------------+
```

The main screen is enough for a measurement. The angles are plain numbers. Until December 2026
each knee had a drawn protractor; the team found it childish, and it took the room that the
charts now have.

## Controls

| First window | Control | Used | Now |
|---|---|---|---|
| Connection | Port, Refresh | always | command bar; the list is read again when it is opened |
| | Connect / Disconnect | always | command bar |
| | Send S after connecting | set-up | Settings, Device |
| Device commands | Start, Pause, Zero | always | command bar, keys S, P, Z |
| Device settings | Stream rate, glitch filter, brace ratio, directions, clamp, Apply | set-up | Settings, Device |
| | Status of the last Apply | set-up | Settings, Device |
| Live values | Angles | always | top left |
| | Raw counts | sometimes | chart Counts |
| Camera | Start / Stop | always | command bar, key C; Esc stops |
| | Source, Rescan | sometimes | panel Camera; new: a second source for the other leg |
| | Leg, smoothing | sometimes | panel Camera |
| | Status text | sometimes | panel Camera and status bar |
| | Latency, exposure, backend, rotation, metrics on raw or smoothed angle | set-up | Settings, Camera |
| Encoder vs camera | Leg, encoder, camera, difference, MAE, RMSE | always | below the angles |
| | Bias, valid pairs, session limits of agreement, peak difference, ankle | sometimes | panel Analysis |
| | Reset comparison | sometimes | panel Analysis |
| Stick figure | 2D / 3D | sometimes | above the figure; remembered |
| | Standing / Sitting | sometimes | above the figure |
| | Knees from the encoders | set-up | Settings, View |
| | Dragging a leg, double click (simulator) | sometimes | on the 2D figure |
| | New: Side / Front | sometimes | upper right corner of the figure, key V; remembered |
| Camera preview | Picture, with two cameras two | always | next to the figure; can be hidden (Settings, View) |
| Link health | All nine values, Reset counters | sometimes | panel Device |
| Recording | Start / Stop | always | command bar, key R |
| | Subject | always | person selector; new persons in People |
| | Task | always | header |
| | File and rows | sometimes | status bar |
| Plots | Angles, difference, ankle, counts, dN, Bland-Altman | always | tabs below the figure |
| | Export Bland-Altman PNG | sometimes | panel Analysis |

## New

| Feature | Where |
|---|---|
| Persons: create, edit, delete, history, progress, backup | People |
| Recordings of a person, without a person, and from an old folder | Recordings |
| Export as CSV, TXT, Excel, with graphs | after a recording, and in Recordings |
| Movements to copy, with a score out of 10; open and save them as files | Movements |
| Where the camera belongs; the page for the calibration is still empty | Camera guide, and in the panel Camera |

## Not yet done

Issue 97 asks for two people who did not build the interface to follow the script
*connect, zero, start, record 30 seconds, save, export, read the statistics*. The guide
for it is "First measurement" in the README of the module; the check itself is open.
