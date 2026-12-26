# Module 2: Desktop Program

The program for a measurement: it reads both knee encoders, measures the same knee with a
camera, compares the two live, and stores, shows and exports the recordings. C++17 with Qt 6
Widgets; the calculations are the C library libkg ([`../core/`](../core/)).

## Start

```bat
run\setup.bat             :: once per computer: compiler, libraries, pose model, build
run\module2_desktop.bat   :: the program
run\test_module2.bat      :: its tests
```

Without a board choose the port **Simulator (no board needed)** and the camera **Simulated
camera**. On Linux: `cmake --preset linux && cmake --build --preset linux`, then
`build/linux/bin/knee_goniometer`.

## First measurement

1. Pair the ESP32 once: Windows *Settings, Bluetooth & devices, Add device*,
   `ESP32_GONIOMETER`, PIN `1234`. Windows creates two COM ports; the *outgoing* one is the
   right one (*More Bluetooth settings, COM Ports*).
2. Choose the port at the bottom left and press **Connect**. Opening a Bluetooth port can take
   ten seconds. The numbers change as soon as packets arrive.
3. **People, New person**: enter a code such as `KG-01` and press *Measure this person*. The name
   is optional. Without a person the recording is stored as Anonymous.
4. Stand with both knees straight, press **Zero (Z)** and keep still. The program waits until
   neither knee has moved for one second, sets the zero and checks that both read 0 degrees.
5. Put the camera beside the person (button **Camera guide**), choose it in the panel **Camera**
   and press **Start camera (C)**. With a camera on each side choose the other one as **Second
   source**: it measures the leg that the first camera does not measure.
6. Enter the task, for example `SQUAT`, press **Record (R)**, do the exercise, press **R** again.
7. The bar at the bottom offers **Show** (curves and results) and **Export** (CSV, text, Excel,
   graphs). Later both are in **Recordings** and in **People**.

Keys: `S` start, `P` pause, `Z` zero, `C` camera, `R` record, `G` large charts, `V` figure from the side or
the front, `Esc` stops the camera. While a text field has the cursor they are ordinary letters.

## The window

| Part | Content |
|---|---|
| Top | Person, task; People, Recordings, Movements, Camera guide; panels Camera, Device, Analysis; Settings |
| Left | The angle of each knee as a number, the range since the last zero, and when the zero was set; camera against encoder with MAE and RMSE of the last 5 s (green below 3 degrees, yellow up to 6) |
| Middle | The figure, **2D or 3D**, from the **side or the front**; it follows all landmarks of the camera, the knees follow the encoders, the camera's leg is drawn beside it. Next to it the camera picture |
| Below | Charts over the whole width: angles, difference, ankle, counts, speed, Bland-Altman. **Large (G)** lets them fill the window; the line above them can be dragged |
| Bottom | Port, Connect, Start, Pause, Zero, Camera, Record |

[`../docs/module2_ui_map.md`](../docs/module2_ui_map.md) says where every control is.

If nobody is in the picture, the figure waits a moment and returns to a calm resting pose; single
wrong landmarks and a second person in the picture are left out (`kg/side_pose.h`).

## Movements

**Movements** keeps exercises to copy. *Record new*: give it a name, describe how it is done, do
it a few times in front of the camera. *Try it*: a small 3D figure shows the movement, and the
person who copies it gets a score out of 10 after every repetition and one sentence of advice.

- *Save file* and *Open file* give a movement to somebody else, also to and from the phone app
  (`.kgmove`).
- The encoders judge the knee: shape, depth, tempo, left and right.
- The camera checks that it was the same movement. A lunge or a seated leg extension with the
  same knee angles as a squat gets a low score. Without the camera the program says that the
  movement was not checked, and the score ends at 6.

The method is in [`../docs/engineering_decisions.md`](../docs/engineering_decisions.md) (14), the
code in `kg/movement.h`.

## Files and personal data

Everything stays on this computer, in `%LOCALAPPDATA%\CSE396 Group 11\Knee Goniometer`:

```text
profiles/<id>/profile.json      one person; only the code is required
profiles/<id>/sessions/         the recordings of this person, CSV with a JSON file each
unassigned/                     recordings without a person
movements/                      movements to copy
settings.ini
```

- Nothing is sent anywhere. File names contain the code, never the name.
- *While a recording runs* the settings of the board are locked: a file has one set of values.
- *Pause* also ends a zeroing that has not finished. Another filter, gear ratio or direction makes
  the zero invalid; another packet rate does not.
- *People, Delete* removes the person with all recordings after a question that names the number
  of files. *Back up* copies them to a folder of your choice.
- An exported report contains the person's name if one was entered. Think of that before you
  pass it on.
- Exports are copies: deleting the person does not delete them.

The CSV has one row per packet. The camera columns hold the last camera sample if it is at most
50 ms old; `valid_flag` is 1 if that knee angle is valid. If a second source was chosen when the
recording began, five columns `camera2_...` follow; until the recording ends the choice cannot be
changed. Recordings of the earlier Python
version are read as well (*Recordings, Folder of an earlier version*).

## Device settings

*Settings, Device* changes the running firmware. The board forgets the values when it is switched
off, so the program sends them again after every connection.

| Setting | Command | Range |
|---|---|---|
| Packet rate | `R<hz>` | 1 to 200, default 50 |
| Glitch filter | `F<ns>` | 0 to 10000, default 1000; press Zero after a change |
| Brace ratio | `G<ratio>` | 0.1 to 10; 1 = one hinge, 2 = geared hinges |
| Directions | `D<l>,<r>` | 1 or -1 |
| Limit to 0 to 180 degrees | `C<0/1>` | off |

## How camera and encoder are paired

- Every packet carries the board's time. It is mapped onto the computer's clock with the fastest
  packets, which removes the jitter of Bluetooth.
- A picture gets its time when it is taken, waits until the encoder data cover that moment, and is
  compared with the angle interpolated between the two neighbouring packets.
- *Delay* (Settings, Camera) shifts the camera. The right value gives the lowest RMSE during a
  smooth movement, for most webcams 30 to 80 ms.
- MAE, RMSE and Bland-Altman use the raw camera angle unless Settings say otherwise.

## Source

| Folder | Content |
|---|---|
| `src/app` | The window, panels and dialogs; `measurement` holds what the window shows |
| `src/device` | Serial port thread, simulated board, camera threads (one or two), simulated camera |
| `src/session` | Persons, recordings, CSV, text and Excel reports |
| `src/plot` | The charts, on the screen and on paper |
| `src/figure`, `src/view3d` | The 2D figure (QPainter) and the 3D figure (OpenGL 3.3) |
| `src/movement` | Movements: store, recording, scoring window |
| `assets` | The 3D character: `build_character.py` makes it in Blender from the base mesh of MPFB (CC0) |

Parts without Qt are C11. `knee_goniometer --help` lists the options, for example `--data` for
another data folder.

## Bench checklist with the real board

| Test | Passed if |
|---|---|
| Stream for one minute | about 50 Hz, nothing lost, no CRC errors (panel Device) |
| Turn each shaft slowly both ways | counts go smoothly up and down, the other side stays still |
| Exactly one turn of the shaft | 20 000 counts, 360 degrees at ratio 1 |
| Bend the knee with the brace on | both angles increase; otherwise reverse that encoder |
| Return to zero after 20 bends | within 0.1 degrees |
| Walk 3 m away | less than 1 % lost |
| Ten minutes on battery, recording | no restart, about 30 000 rows |

## Open

- Not tried with the real board, a real camera and both together: see the checklist.
- Issue 97: two people who did not build the program follow *First measurement*.
