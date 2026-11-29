# Module 1: Hardware & Encoder Signal Processing

## Overview

This module encapsulates the embedded systems layer responsible for high-precision knee joint flexion angle measurement. Running on an ESP32 microcontroller, the firmware decodes quadrature signals from two 5000 PPR incremental rotary encoders (left and right knees) using dedicated hardware Pulse Counter (PCNT) peripherals. Angle telemetry is packetized and transmitted at $50\text{ Hz}$ over Bluetooth Classic SPP to desktop and mobile hosts.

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
* **STREAMING:** Telemetry packets transmitted at a steady 50 Hz.
* **CMD_ZERO (`'Z'`):** Handled as an *instantaneous action*, not a state — the
  current PCNT counts are latched into $N_{offset}$ and the device stays in
  whichever state it was already in. A `'Z'` sent mid-stream therefore re-zeroes
  without interrupting telemetry.

> `device_state_t` in [`include/telemetry_packet.h`](include/telemetry_packet.h)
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
[`include/telemetry_packet.h`](include/telemetry_packet.h) and mirrored by
`shared/packet_parser.py` (`<2sIIiiffH`) and `module4_mobile_app/src/config/protocol.ts`.

### Control Protocol (Single-Byte ASCII)

| Command | Character | Description |
|---|---|---|
| **Zero** | `'Z'` | Calibrates current position as $0.0^\circ$ baseline |
| **Start** | `'S'` | Begins periodic 50 Hz telemetry streaming |
| **Pause** | `'P'` | Halts telemetry streaming |

## Source Code Layout

| File | Responsibility |
|---|---|
| `include/config.h` | **All** GPIO pin numbers, PCNT limits, Bluetooth names, self-test switch. The only file to edit if the physical wiring changes. |
| `include/telemetry_packet.h` | Packet struct, command/state enums, resolution and angle-limit constants. Data layout only, no functions. |
| `include/packet_core.h` / `src/packet_core.c` | CRC-16, counts-to-angle conversion, 28-byte packet framing. |
| `src/main.c` | PCNT quadrature setup, overflow ISR, Bluetooth SPP server, `Z`/`S`/`P` handling, 50 Hz telemetry task, serial debug task. |
| `src/CMakeLists.txt` | ESP-IDF component registration (source list + include dirs). |
| `sdkconfig.defaults` | Kconfig options that actually enable Bluetooth Classic + SPP. |

## Build & Flash (PlatformIO)

```bash
cd module1_hardware_encoder
pio run
pio run --target upload
pio device monitor --baud 115200
```

## Terminal Test (no Bluetooth/GUI needed, real board required)

See [docs/NEXT_STEPS.md](docs/NEXT_STEPS.md) for how to watch live
angle/count values on `pio device monitor` while rotating an encoder by
hand, and for the GPIO loopback self-test to use while the real encoder
signal lines are disconnected for soldering.

## TODO Checklist

- [x] Configure PCNT Unit 0 and Unit 1 for dual quadrature decoding (draft in `src/main.c`)
- [x] Implement hardware glitch filtering on PCNT inputs
- [x] Implement 16-bit PCNT overflow/underflow interrupt handler for 32-bit tracking
- [x] Initialize Bluetooth Classic SPP server with name `ESP32_GONIOMETER`
- [x] Implement 50 Hz FreeRTOS periodic timer task
- [x] Implement CRC-16/CCITT calculation function
- [x] Implement ASCII command parser (`'Z'`, `'S'`, `'P'`)
- [ ] **Bench validation** (requires real hardware, see `TODO(bench)` comments in `src/main.c`):
  - [ ] Confirm 20,000 counts per mechanical revolution per encoder
  - [ ] Confirm device is discoverable/connectable over Bluetooth as `ESP32_GONIOMETER`
  - [ ] Confirm sustained >=48 Hz telemetry rate with <1% packet loss over 5 minutes
  - [ ] Confirm angle readings at 0/30/60/90/120 degree reference positions (MAE <= 2 degrees)
