# Engineering Decisions

Technical disagreements and dead ends of the project, how the team reacted, and what came
out of it. Raw material for the final report: **keep this file as it is until the report
is written**, and add to it when a decision changes.

Each entry: the question, the options, what was decided and why, how it turned out.

## 1. Where to put the camera: what it must see

- **First plan** (`experiment_protocol.md`, section 3): one camera at knee height, 2.5 to
  3 m away, at a right angle to the movement, and for privacy only the body from the waist
  down in the picture.
- **What happened.** MediaPipe finds a person by the head and the torso first. On the same
  recording it found the person in 90 of 90 frames with the whole body, in 88 of 90 from
  the shoulders down, and in **8 of 90** with the legs only. The privacy rule and the
  measurement contradicted each other.
- **Reaction.** The camera goes to about hip height, 2.5 to 3 m away, from the side, with
  at least shoulders to feet in the picture. The program says so when it finds nobody for
  three seconds.
- **Open.** The protocol still describes the first plan. It has to be corrected, and
  privacy has to be kept in another way (no video saved unless asked for, blurred faces, or
  consent).

## 1b. One camera, two, or three with the laptop's own

- **The idea.** One camera to the left, one to the right, and the laptop in front, all
  calibrated, for both knees at once and a stable 3D figure. Would that be fully stable?
- **For.** Both knees at the same time, neither hidden by the other leg. Less error when
  the person turns: a leg turned 30 degrees away from the camera makes a knee angle of 45
  degrees look like about 41. Depth is calculated instead of guessed.
- **Against.** Calibration corrects lenses and positions, not MediaPipe's own error in
  finding the knee. Finding the pose takes about 29 ms per camera, so three cameras one
  after the other leave roughly 11 frames per second. The laptop camera reaches 15 frames
  per second at most, delivers its picture upside down through one interface, and moves
  whenever the screen does, which breaks the calibration. Cameras do not take their
  pictures at the same moment: 20 ms are 1 to 2 degrees in a fast movement. Left and right
  cameras facing each other see depth along almost the same line, so only the front camera
  would have made 3D possible.
- **Suggested order.** Two side cameras without 3D first, the laptop camera later, and the
  encoder decides whether 3D is better.
- **Decision, first.** Put aside in favour of finishing the port to C. One camera from the side
  measures the nearer leg.
- **Decision, December 2026.** The desktop program takes a **second camera without
  calibration**. Each camera has its own thread and measures one leg; the second one always
  takes the leg that the first one leaves. Each knee is compared with its own encoder, and a
  recording has columns for both. For the figure the leg of the second camera is turned into the
  view of the first one: hips and shoulders say how the person stands in each picture
  (`kg/two_views.h`). If one camera fails, the other goes on alone.
- **What this does not give.** The depth of each camera is still a guess of the model, so
  neither angle gets more exact than with one camera. Triangulation needs calibrated cameras
  and stays open in issues 69 to 73.
- **The phone keeps one camera.** It has to be held or put somewhere, and Android phones do not
  reliably open two cameras at the same time.
- **Not measured yet.** Two real cameras at once: whether the USB bus carries both, and how many
  pictures per second remain. The tests use simulated and fake cameras.

## 1c. A camera at 45 degrees, and the figure from the front

- **Idea.** Put the camera in front and to the side at 45 degrees, so that it sees both legs and
  the program can show the person from the front too.
- **Checked.** From the side the knee angle lies in the picture. At 45 degrees a part of the
  bend points towards the camera, where a single camera only guesses. In the picture alone a knee
  bent by 90 degrees in a squat (thigh and shank both 45 degrees from the vertical) looks like
  71 degrees.
- **Decision.** The figures got a switch **Side | Front**; the camera stays at the side for
  measuring. From the front the program shows the angle as a number and draws no arc, because an
  arc seen from the front would show another angle than the number.
- **Limit.** The 3D figure bends arms and legs only forwards and backwards. An arm that waves to
  the side moves in the 2D figure from the front, not in 3D.
- **A shoulder for both views.** With the front view the shoulder of a raised arm showed: the arm
  turns about the axis through both shoulders, so the round cap on top of the shoulder came to
  lie below, beside the chest, as if the arm were cut off. The first repair, other joint weights
  for the cap, looked right from the front and twisted the shoulder seen from the side. The
  second one follows the body: the shoulder blade turns with a raised arm, so arm and cap move
  towards the middle of the body. That is a movement in the depth of the side view, where nothing
  changes its outline, and the joints keep their angles.

## 2. What the camera angle is compared with

- **Question.** Is the camera checked against the encoder, or both against something else?
- **Decision.** The encoder is the reference (20,000 counts per turn, 0.018 degrees per
  count). The camera is reported with MAE, RMSE, bias and Bland-Altman limits of agreement.
- **Consequence.** The figure can bend its knees by the encoder angle while a dashed leg
  shows what the camera saw, so the difference is visible.

## 3. The camera picture kept changing

- **Problem.** Automatic exposure and white balance react when the person moves, so the
  landmarks move as well. In weak light the exposure gets longer: the same camera gave 30
  frames per second in the lab at midday and 10 to 15 in a room with one lamp. The laptop
  camera hangs with Windows' Media Foundation; the side camera needs it for its full rate.
- **Reaction.** The controls settle for 1.5 s and are then locked. A value that darkens the
  picture or costs more than 20 % of the frame rate is not used. A camera that does not
  deliver is opened again through the other interface. Capture runs in its own thread.
- **Consequence.** The C++ version had to keep all of it. MSYS2 builds OpenCV without Media
  Foundation, so that part of OpenCV is built separately as a plug-in.

## 4. Smoothing: steady or immediate

- **Problem.** The shown angle trembled while standing still. Stacking filters (median plus
  3 Hz low-pass) calmed it but was 200 ms late in squats. The low-pass filter was designed
  for 30 frames per second and ran at 21, so it was slower than planned.
- **Reaction.** One Euro filters, strong when the knee is still and weak when it moves,
  working with the measured frame times. The number on the screen changes only from 0.8
  degrees on.
- **Measured** on the two baseline recordings: swing within one second while standing 1.71
  degrees before and 0.84 after; delay in squats 120 ms before and 160 ms after.
- **Rule.** The raw angle is always kept, and it is what the statistics use unless chosen
  otherwise.
- **Not solved.** A slow drift of a few degrees over tens of seconds. No filter that works
  live can remove it without seconds of delay.

## 5. Encoder and camera do not arrive at the same time

- **Problem.** Bluetooth delays packets by a changing amount and a camera frame is older
  than it looks. Comparing the latest two values gave errors that were only delay.
- **Decision.** Every packet carries the board's time. The smallest delay seen so far puts
  it on the computer's clock, the encoder angle is interpolated at the moment of the frame,
  and a camera delay can be set (tuned until the RMSE is lowest).

## 6. From Python and TypeScript to C and C++

- **Why.** The course asks for as much C as possible.
- **Rule.** Everything that needs no window and no camera library is C11 (`core/`, called
  libkg). C++17 is used only where Qt or OpenCV is touched. The phone's screens stay
  TypeScript, its calculations call libkg.
- **How it was kept correct.** The old code was the reference. Its results were written to
  files (`tests/golden/`) and the C functions have to give the same numbers. For a while
  the Python tests also ran on top of the C code.
- **Surprise.** The number of lines went up, not down: C has no built-in lists, text
  functions or automatic memory, headers repeat every declaration, and tests and reference
  data were added.
- **Bugs found on the way** were fixed in the old code first, in commits of their own, and
  never copied. They are listed in `docs/porting/`.

## 7. MediaPipe without Python

- **Problem.** MediaPipe is normally used from Python; there is no ready C or C++ package
  for Windows. It was the riskiest part of the port, so it was tried before anything else.
- **Decision.** The official Python package (0.10.35) contains a library with a C
  interface. It is loaded at run time; version and checksum are fixed, and it is not part
  of the repository.
- **Risk.** The package has no header file for it. The structures were taken from the source
  of the same version and compared field by field, and this has to be repeated before the
  version is raised.

## 8. The phone app: native module or web code

- **Problem.** Expo Go cannot load C code. Keeping a TypeScript copy of the calculations
  would have meant two versions of every formula.
- **Decision.** A small Kotlin and JNI module calls libkg on Android. Tests and the browser
  version run the same C code as WebAssembly. Code inside web views (camera, 3D) stays
  TypeScript, because it cannot reach native code.
- **Consequence.** The app no longer opens in Expo Go; an APK or a development build is
  needed. There is no iOS version of the module.

## 9. The window: Qt Widgets without a browser inside

- **Question.** The Python program showed its 3D figure with three.js in a built-in web
  browser (Qt WebEngine).
- **Decision.** Qt 6 Widgets, an own OpenGL view and an own chart widget. No WebEngine, Qt
  Charts or Qt Serial Port; the serial port is the C code the console tools already use.
- **Why.** A browser engine for one figure costs more memory and start time than the rest
  of the program, and it would have kept JavaScript in the desktop part.

## 10. The figure made strange movements

- **Problem.** When the camera lost the person, or guessed a hidden leg, the 3D figure
  twisted, slid or bent sideways. A single camera guesses depth badly, and every joint went
  back to its resting place on its own.
- **First reaction.** Smoothing, holding a joint for a second, hinge knees. Better, but
  still visible: the figure could be turned freely, so every depth error was visible too.
- **Decision.** The figure is seen only from the side. It has flexion angles instead of
  free 3D joints, so it cannot twist. Impossible frames are rejected *before* the filters.
  A hidden leg follows the visible one. When the person is lost, the whole body stops,
  returns to standing as one, and follows again only after several good frames.
- **Given up.** Turning the figure with the mouse, and movements to the side.

## 11. The character

- **Before.** First capsules, then a low-poly model that the team also uses in the phone
  app. Both looked like toys.
- **Decision.** A model built by a Blender script in the repository, so its origin and licence are
  clear and it can be rebuilt. The first one was entirely our own; the present one starts from an
  open base mesh (section 17). It is exported to a small file of our own that a C loader reads; a
  glTF reader would have needed a JSON library.

## 12. Personal data

- **Decision.** Profiles and recordings stay on the computer, in the user's own data
  folder. A code is required, a name is optional. Folders are named with a random number,
  not with the person. Deleting a person deletes the recordings after showing how many
  files that is.

## 13. Where shared recordings and movements live

**Question.** The desktop program and the phone app connect to the same ESP32. Should they
share recordings and movements through its memory?

**Facts.** The board has 4 MB of flash, about 2.9 MB of it unused. A recording needs about
1.4 KB per second, so roughly 34 minutes fill it. The Bluetooth link serves one program at a
time, has a fixed PIN and no encryption of its own that we rely on, the packets are a one-way
stream, and the board has no clock. Recordings of persons are health data.

| Option | For | Against |
|---|---|---|
| 1. Everything on the board | one place | full after about 34 minutes; personal data on a device that can be lost; writing flash can disturb the stream |
| 2. Movements on the board, recordings on each device | movements (1 to 4 KB) appear in both programs | new firmware storage and a protocol with acknowledgement |
| 3. Each device keeps its own data, movements are exchanged as files | no change of the firmware; personal data stay where they were recorded | sending the file is a manual step |
| 4. Cloud | automatic | server, accounts, responsibility for health data |
| 5. The board as a temporary store: it records, the phone fetches the recording and the board deletes it after a confirmed transfer | works without a phone or computer nearby; the board does not fill up | the work of option 2 plus a safe transfer; encoder angles only, no camera; the recordings collect on the phone, so the desktop program still needs a file |

**State.** Option 3 is recommended first; both programs use one file format, so 2 or 5 can
follow. Option 5 was the team's own idea. The board may delete a recording only after the
phone has stored it and confirmed its checksum. Decided: recordings made by the board alone
contain encoder angles only, because the camera and MediaPipe run on the computer or phone,
not on the ESP32. The team then chose to build option 5 in addition to option 3.

## 14. Scoring a copied movement: encoder and camera together

**Question.** Somebody chooses a recorded movement and copies it. The encoders measure the
knees well, but a seated leg extension, a lunge or a heel curl can have the same knee angles
as a squat. How does the program notice that it was another movement?

**Options.** Knee angles only; points for the camera's angles added to the knee's points; the
camera as a check on the whole score; comparing the drawn 2D or 3D figures as pictures.

**Decision.** The encoders judge the quality of the knee movement: shape, depth, tempo, left
and right. The camera checks that it is the same movement: direction of the trunk and of the
thigh against the vertical, at the same phase. The result multiplies the score, because added
points would still give a wrong movement about 7 of 10. The figures are not compared as
pictures: they are drawn from these angles, so a picture adds nothing but noise. Without a
camera the program says "movement not checked" and gives at most 6 of 10. The ankle is not
used for the check, because shoes and the floor cause errors of 10 to 15 degrees.

**Second opinion.** The factor, the cap of 6 instead of 7, leaving out the ankle and the wider
limits came out of a review of the first plan, which used joint angles only as advice.

## 15. The look of the 3D figure

The first character wore sports clothes. Hems and sleeves tore in deep squats and drew the eye
away from the knee. The team chose one matte grey anatomy figure: one continuous surface, no
clothes to go wrong, and the coloured knee arcs are the only strong colours in the picture.

It is made by a script (`module2_desktop/assets/build_character.py`), not drawn by hand. The first
figures were changed many times, and with a script every change can be repeated and checked: one
closed surface, a height of 1.75 m, soles on the floor, a size the program accepts. How the bent
joints look was judged by eye, from pictures of standing, sitting, a lunge and a 142° squat.

## 16. One report for three programs

The desktop exported Excel files first. The phone needed the same file, and the first idea was a
JavaScript library. Then two programs would have calculated the same statistics in two languages,
and a teacher who compares two files would find small differences. The C code moved to
`core/report/` instead: a recording goes in as text, the bytes of the file come out.

- It is not part of libkg. It allocates memory and needs libxlsxwriter; libkg does neither and has
  to fit on the ESP32.
- On Android it is a second native module, on the web a second WebAssembly file. The first one
  uses the free memory behind its data directly and would collide with `malloc`.
- libxlsxwriter usually writes temporary files. On the phone and the web it works in memory.
- The first workbook on the web failed with "memory access out of bounds": the library needs more
  than the 64 KB of stack that are usual in WebAssembly. It has 1 MB now.

## 17. A body that moves like one

The first grey figure was made from nothing, by a script. It was clean, but too thin, and the team
wanted an athletic body. Four ways were compared:

| Way | For | Against |
|---|---|---|
| Our own script again | all our work | shoulders, buttocks and the back of the knee are hard to get right |
| MPFB, the current project of the MakeHuman team | made for this, one control per muscle, data under CC0 | the look is known |
| MHR (Meta), SOMA (NVIDIA) | newest, from body scans | an average body, no control per muscle, needs PyTorch |
| Commercial models | finished | licence does not allow it in a public repository |

We took MPFB's mesh and its muscle controls and model the rest on top. A second opinion advised
against the strongest muscles: they look like a cartoon and hide the bones that matter when a
goniometer is placed.

What makes the movement look natural, without touching the measured angles:

- **Muscles work.** Six groups on each side swell and flatten. The thigh of a leg that carries the
  body is tense, that of a sitting person is not until the shank is lifted.
- **The shoulder goes up and inwards with the arm**, as collar bone and shoulder blade do.
- **Bending forwards starts at the hips**; the back stays nearly straight.
- **Arms hang relaxed**, with slightly bent elbows.

Left out on purpose:

- *The knee's moving axis.* In a real knee the axis shifts by about a centimetre. Drawn like that,
  the figure would show another angle than the encoder. The number has to agree with the picture.
- *Breathing and swaying.* In a measuring instrument, movement that nobody made looks like noise
  of the sensor.

## 18. A zero that cannot go wrong unnoticed

The board takes the position of the moment it gets the command as 0 degrees. The old program sent
the command when the button was pressed. In a test with the simulator the button was pressed during
a squat: every angle afterwards was wrong by the same amount, and only the figure looked odd. With a
real person the same happens when somebody sways or is still standing up.

The program now waits until both encoders have kept still for one second, sends the command and
checks that both knees really read 0 degrees. If a knee moves for ten seconds, nothing is changed
and the program says so. The main window shows when the zero was set, and warns if it was not set
since the connection began. A zero in the middle of a recording is not possible any more.

The program cannot know whether the still knees are straight; it can only ask for it.
