# Module 1: Hardware & Encoder Signal Processing

## Overview

This module encapsulates the embedded systems layer responsible for high-precision knee joint flexion angle measurement. Running on an ESP32 microcontroller, the firmware decodes quadrature signals from two 5000 PPR incremental rotary encoders (left and right knees) using dedicated hardware Pulse Counter (PCNT) peripherals. Angle telemetry is packetized and transmitted at a default rate of $50\text{ Hz}$ over Bluetooth Classic SPP to desktop and mobile hosts.

## Hardware Components

| Component | Description |
|---|---|
| **ESP32-DevKitC** | Dual-core 240 MHz microcontroller with native Bluetooth Classic support |
| **Incremental Encoders (x2)** | 5000 PPR, differential line driver output ($A, \bar{A}, B, \bar{B}$), left and right knees |
| **AM26LV32 Line Receiver (x1)** | 3.3 V quad differential line receiver (SOIC-16 on a DIP adapter); all four receivers used, two per encoder |
| **Power Chain** | 18650 Li-ion cell → 2 A fuse → TP4056 charger/protection → switch → MT3608 boost (5.0 V); ESP32 on-board regulator supplies 3.3 V; optional 0.5 A PTC on the encoder 5 V line |
| **Passives** | $120\,\Omega$ differential termination resistors (only needed for cable runs > 1.5 m), 100 nF decoupling capacitors |

## Wiring Architecture

For detailed pin assignments and schematic tables, refer to [docs/WIRING.md](docs/WIRING.md).
For the full breadboard assembly order (power rails, fuse, decoupling caps,
soldering notes) see [docs/BREADBOARD_ASSEMBLY.md](docs/BREADBOARD_ASSEMBLY.md).

```text
Encoders (Differential Output)
    A+/A-, B+/B-
        │
        ▼
AM26LV32 Differential Receiver
    Single-ended 3.3V TTL output (A, B)
        │
        ▼
ESP32 GPIO Pins
    Dedicated PCNT hardware counter input channels
```

* **Left Encoder:** AM26LV32 receivers 1–2 (pins 3, 5) $\rightarrow$ ESP32 PCNT Unit 0 (GPIO 18, GPIO 19)
* **Right Encoder:** AM26LV32 receivers 3–4 (pins 11, 13) $\rightarrow$ ESP32 PCNT Unit 1 (GPIO 22, GPIO 23)

## Angular Resolution Calculation

With 5000 Pulses Per Revolution (PPR) and 4x quadrature edge decoding:

$$\text{Counts Per Revolution} = 5000 \times 4 = 20{,}000\text{ counts/rev}$$
$$\text{Angular Step} = \frac{360^\circ}{20{,}000} = 0.018^\circ/\text{count}$$
$$\theta(t) = d \cdot \left(N(t) - N_{offset}\right) \times 0.018^\circ \times r$$

* $d = \pm 1$ — counting direction of each encoder (`LEFT_ENCODER_DIRECTION`,
  `RIGHT_ENCODER_DIRECTION` in `include/config.h`). The two encoders are
  mounted as mirror images, so one of them normally needs $d = -1$ to make
  flexion positive.
* $r$ — knee angle per encoder shaft angle (`KNEE_ANGLE_PER_ENCODER_ANGLE`):
  $1.0$ for a single-axis hinge brace, $2.0$ for a geared two-joint brace with
  the encoder on one joint (each count is then $0.036^\circ$ of knee angle).

This level of resolution provides sub-tenth degree precision, exceeding typical clinical requirements.
The transmitted angle is **not** clamped by default, so hyperextension and zero drift
remain visible when the encoder is used as the reference for the camera. Clamping to
$[0^\circ, 180^\circ]$ can be switched on with `ANGLE_CLAMP_ENABLE` in `include/config.h`.
The raw `left_count` / `right_count` fields are never clamped.

## Firmware Architecture

### Device State Machine

```text
        ┌──────(CMD_PAUSE)───────┐
        │                        │
        ▼                        │
     IDLE  ──────(CMD_START)──► STREAMING
        │                        │
        └──(CMD_ZERO)─┐   ┌─(CMD_ZERO)─┘
                      ▼   ▼
             sample N_offset, state unchanged
```

* **IDLE:** Connected (or not yet connected), waiting for commands; telemetry halted. This is also the state entered on client disconnect.
* **STREAMING:** Telemetry packets transmitted at a steady rate (50 Hz by default).
* **CMD_ZERO (`'Z'`):** Handled as an *instantaneous action*, not a state — the
  current PCNT counts are latched into $N_{offset}$ and the device stays in
  whichever state it was already in. A `'Z'` sent mid-stream therefore re-zeroes
  without interrupting telemetry.

> `device_state_t` in [`telemetry_packet.h`](../core/include/kg/telemetry_packet.h)
> also declares `STATE_CALIBRATING`, reserved for a future multi-sample
> averaging calibration routine. The current firmware never enters it.

### Binary Packet Specification (28 Bytes)

| Field | Type | Size | Description |
|---|---|---|---|
| `header` | uint8[2] | 2 B | Fixed sync header: `0xAA`, `0x55` |
| `seq_num` | uint32 | 4 B | Incremental sequence counter |
| `timestamp_ms` | uint32 | 4 B | Milliseconds since ESP32 boot |
| `left_count` | int32 | 4 B | Left knee raw quadrature count (unclamped) |
| `right_count` | int32 | 4 B | Right knee raw quadrature count (unclamped) |
| `left_angle` | float32 | 4 B | Left knee angle in degrees (unclamped by default) |
| `right_angle` | float32 | 4 B | Right knee angle in degrees (unclamped by default) |
| `crc16` | uint16 | 2 B | CRC-16/CCITT-FALSE (poly `0x1021`, init `0xFFFF`) over bytes 0-25 |

All multi-byte fields are little-endian. The layout is defined once in
[`core/include/kg/telemetry_packet.h`](../core/include/kg/telemetry_packet.h) and used by the firmware and, through libkg, by all programs.

### Control Protocol

| Command | Character | Description |
|---|---|---|
| **Zero** | `'Z'` | Calibrates current position as $0.0^\circ$ baseline |
| **Start** | `'S'` | Begins telemetry streaming (50 Hz default) |
| **Pause** | `'P'` | Halts telemetry streaming |

Settings are sent as newline-terminated lines; their limits match
`core/include/kg/commands.h` and `handle_config_line()` in `src/main.c`:

| Command | Setting | Accepted range |
|---|---|---|
| `R<hz>` | Telemetry stream rate | 1–200 Hz |
| `F<ns>` | PCNT glitch filter width; 0 disables it | 0–10,000 ns |
| `G<ratio>` | Knee angle per encoder shaft angle | 0.1–10.0 |
| `D<l>,<r>` | Counting direction for each encoder | +1 or -1 |
| `C<0\|1>` | Clamp angle to 0°–180° | 0 or 1 |

### Recordings on the Board

The board can record both angles in its own flash without a host: press the BOOT button shortly, or
send `B`. A host fetches the recordings later and the board deletes one only with the checksum of the
complete copy. **Not tried on a board yet**; design, commands (`L B E Q X T`), LED signs and the open
hand tests are in [docs/board_recording.md](../docs/board_recording.md).

After pulling this change delete the generated `sdkconfig.esp32dev` once, because the partition table
and some options in `sdkconfig.defaults` are new.

## Source Code Layout

| File | Responsibility |
|---|---|
| `include/config.h` | **All** GPIO pin numbers, PCNT limits, Bluetooth names, self-test switch. The only file to edit if the physical wiring changes. |
| `../core/include/kg/telemetry_packet.h` | Packet struct, command/state enums, resolution and angle-limit constants. Data layout only, no functions. |
| `../core/include/kg/packet_core.h` / `../core/src/packet_core.c` | CRC-16, counts-to-angle conversion, 28-byte packet framing. The only copy: the firmware and the host library libkg both compile it. |
| `src/main.c` | PCNT quadrature setup and driver-managed overflow accumulation, Bluetooth SPP server, `Z`/`S`/`P` and `R`/`F`/`G`/`D`/`C` handling, 50 Hz-default telemetry task, serial debug task. |
| `src/recorder.c`, `include/recorder.h` | Recordings on the board: sampling interrupt, storage task, BOOT button, LED. |
| `../core/src/board_log*.c` | Format, storage and transfer of the recordings; tested on the computer. |
| `partitions.csv` | Flash layout: 1.5 MB for the app, 2.4 MB for recordings. |
| `src/CMakeLists.txt` | ESP-IDF component registration (source list + include dirs). |
| `sdkconfig.defaults` | Kconfig options that actually enable Bluetooth Classic + SPP. |

## Build & Flash (PlatformIO)

```bash
cd module1_hardware_encoder
pio run
pio run --target upload
pio device monitor --baud 115200
```

## Unit Tests (no board required)

`core/src/packet_core.c` holds the CRC-16, pulse-to-angle and packet-framing maths
and includes no ESP-IDF header, so it compiles and is tested on the host:

```bat
run\test_module1.bat
```

```bash
gcc -std=c11 -Wall -Wextra -I core/include -I module1_hardware_encoder/include \
    -o build/test_packet_core \
    tests/module1_hardware_encoder/test_packet_core.c \
    core/src/packet_core.c -lm && ./build/test_packet_core
```

The suite checks the CRC reference vector `0x29B1`, the issue_04 bench angles
(0/30/60/90/120°), the zero offset, direction and brace ratio, clamping, the
28-byte layout and the consistency of `config.h` with
`telemetry_packet.h`. It runs in CI on every push.

## Guided Bench Test (real board, USB or Bluetooth)

```bat
run\module1_bench_test.bat --port COM7 --side both          :: USB console
run\module1_bench_test.bat --bluetooth COM6 --side both     :: Bluetooth SPP
```

With `--bluetooth` (the paired ESP32's *Outgoing* COM port) the program sends
`S` and `Z`, decodes the 28-byte packets with libkg, also
grades the packet rate (~50 Hz), lost packets (< 1 %) and CRC errors, and
sends `P` at the end. Close the Module 2 window or the phone app first: the
ESP32 accepts one Bluetooth client at a time.

`tools/bench_test.c` reads the same console lines and walks
through the hardware checks step by step, asking you to turn each shaft:

| Step | Pass criterion |
|---|---|
| Link | Console lines at ~5 Hz (USB) / packets at ~50 Hz (Bluetooth) |
| Still (10 s) | Count spread ≤ 2 |
| Direction | Forward and backward turns count with opposite signs |
| Full turn (marked) | 20 000 counts ± 1 % |
| 10 swings, back to the mark | Within ± 10 counts (± 0.18°) |
| Cable wiggle (10 s) | Count spread ≤ 2 |
| Crosstalk (`--side both`) | The other encoder stays within 2 counts |
| Lost packets / CRC errors (Bluetooth) | < 1 % / 0 |
| Reboots | None |

It prints a PASS / WARN / FAIL summary with hints and saves every reading to
`module1_bench_log.csv`. Add `--live` to skip the steps and just watch both
angles (and counts, rate, lost packets) on one updating line. Each step measures the change from its own starting
count, so the result does not depend on the power-up position.

## Terminal Test (real board, no Bluetooth or GUI needed)

```bat
run\module1_monitor.bat
```

`debug_print_task` in `src/main.c` prints both encoders every 200 ms to the
USB serial console, independently of Bluetooth and of the streaming state, so
the very first bench check needs nothing but a USB cable:

```text
LEFT  count=   123 angle=   2.21 deg | RIGHT count=     0 angle=   0.00 deg | dropped=0
```

1. `run\module1_build.bat upload` to flash, then `run\module1_monitor.bat`
   (or `pio run --target upload` and `pio device monitor --baud 115200`).
2. Turn an encoder shaft by hand: the counts must change immediately. If they
   do not, the wiring or the pin map is wrong — the AM26LV32 pinout is the
   first thing to re-check, as its order is not intuitive (pins 4 and 12 are
   *enable*, pin 5 is an *output*; the correct table is in
   [docs/WIRING.md](docs/WIRING.md) §2).
3. Turn exactly one full revolution: the count must change by **20000**
   (5000 PPR × 4), which is the issue_01 acceptance criterion.
4. If a knee reads a negative angle when it bends, flip that side's
   `*_ENCODER_DIRECTION` in `include/config.h` — with mirror-mounted encoders
   one of them counting the other way is normal. For a geared two-joint
   brace, set `KNEE_ANGLE_PER_ENCODER_ANGLE` to `2.0f`.
5. Verify with a multimeter or scope that the AM26LV32 outputs (pins 3, 5,
   11, 13) stay at 3.3 V logic level, and correct `docs/WIRING.md` if the
   built circuit differs.

While the real encoder lines are unsoldered, set
`ENABLE_QUADRATURE_SELF_TEST` to 1 in `include/config.h` and reflash: the
firmware then bit-bangs a synthetic quadrature signal on `GPIO_SELFTEST_A/B`
to jumper into an encoder input, which proves the PCNT, angle and output path
with two wires ([docs/BREADBOARD_ASSEMBLY.md](docs/BREADBOARD_ASSEMBLY.md)
§2).

Bluetooth side (issue_03): pair with `ESP32_GONIOMETER` (PIN `1234`), then
send `S` (streaming starts), `P` (stops) and `Z` (angles restart near zero)
from any SPP terminal — or use Module 2, whose Link health panel counts the
rate, lost packets, CRC errors and restarts for the 5-minute stress test.
Angle calibration (issue_04): compare 0/30/60/90/120° against a calibrated
goniometer; the mean absolute error must stay within 2°.

## TODO Checklist

- [x] Configure two PCNT units for dual quadrature decoding (`src/main.c::pcnt_init_encoders()`)
- [x] Implement hardware glitch filtering on PCNT inputs
- [x] Enable driver-managed 16-bit PCNT overflow/underflow accumulation for 32-bit tracking
- [x] Initialize Bluetooth Classic SPP server with name `ESP32_GONIOMETER`
- [x] Implement a FreeRTOS telemetry task with a 50 Hz default period
- [x] Implement CRC-16/CCITT calculation function
- [x] Implement ASCII command parser (`'Z'`, `'S'`, `'P'`, plus settings lines `'R'`, `'F'`, `'G'`, `'D'`, `'C'`)
- [ ] **Bench validation** (requires real hardware, see `TODO(bench)` comments in `src/main.c`):
  - [ ] Confirm 20,000 counts per mechanical revolution per encoder (needs bench validation)
  - [ ] Confirm device is discoverable/connectable over Bluetooth as `ESP32_GONIOMETER` (needs bench validation)
  - [ ] Confirm sustained >=48 Hz telemetry rate with <1% packet loss over 5 minutes (needs bench validation)
  - [ ] Confirm angle readings at 0/30/60/90/120 degree reference positions (MAE <= 2 degrees) (needs bench validation)
