# Hardware Wiring Guide

> Dual-Encoder Knee Goniometer — Rotary Encoders, Differential Receivers & ESP32 Pinout

## 1. Overview

The incremental optical/magnetic encoders output high-speed differential RS-422 pairs ($A, \bar{A}, B, \bar{B}$) which cannot be directly connected to the ESP32 GPIOs. An AM26C32 quad differential line receiver IC converts these complementary signals to single-ended 3.3V TTL/CMOS logic levels for the ESP32 hardware Pulse Counter (PCNT) peripherals.

---

## 2. AM26C32 Pin Reference (DIP-16 / SOIC-16)

> **Read this table before wiring anything.** The pin order is not
> sequential per receiver — pin 4 and pin 12 are the shared output enables,
> and the outputs (`1Y`, `2Y`) are interleaved with the inputs. Connecting a
> differential encoder pair to pin 4/pin 5 (as an earlier revision of this
> document incorrectly stated) drives an enable input and an output pin, which
> will not work and can damage the device.

```text
          ┌───────∪───────┐
   1B   1 │               │ 16  VCC
   1A   2 │               │ 15  4B
   1Y   3 │   AM26C32     │ 14  4A
   G    4 │               │ 13  4Y
   2Y   5 │   (top view)  │ 12  G (active-low enable)
   2A   6 │               │ 11  3Y
   2B   7 │               │ 10  3B
   GND  8 │               │  9  3A
          └───────────────┘
```

| Receiver | Non-Inverting Input (A) | Inverting Input (B) | Output (Y) |
|---|---|---|---|
| **1** (used — Channel A) | Pin 2 (`1A`) | Pin 1 (`1B`) | Pin 3 (`1Y`) |
| **2** (used — Channel B) | Pin 6 (`2A`) | Pin 7 (`2B`) | Pin 5 (`2Y`) |
| 3 (unused) | Pin 9 (`3A`) | Pin 10 (`3B`) | Pin 11 (`3Y`) |
| 4 (unused) | Pin 14 (`4A`) | Pin 15 (`4B`) | Pin 13 (`4Y`) |

Output logic: $Y$ is HIGH when $V_A - V_B > V_{th}$, so the encoder's
`+` lead goes to the **A** input and the `-` lead to the **B** input.

---

## 3. Encoder $\rightarrow$ AM26C32 Pinout

Both encoders wire to their own AM26C32 identically (only the ESP32-side
output pins differ, see section 4):

| Encoder Lead | Signal | AM26C32 Pin | Receiver Function |
|---|---|---|---|
| **A+** | Channel A (+) | **Pin 2** (`1A`) | Receiver 1 Non-Inverting Input |
| **A-** | Channel A (-) | **Pin 1** (`1B`) | Receiver 1 Inverting Input |
| **B+** | Channel B (+) | **Pin 6** (`2A`) | Receiver 2 Non-Inverting Input |
| **B-** | Channel B (-) | **Pin 7** (`2B`) | Receiver 2 Inverting Input |
| **VCC** | Encoder Supply | — | +5V Regulated Rail |
| **GND** | System Ground | — | Common Ground Rail |

---

## 4. AM26C32 $\rightarrow$ ESP32 GPIO Connections

With 4x quadrature decoding both GPIOs of a pair act as *both* an edge
input and a level (direction) input — the ESP32 PCNT unit uses two
channels that swap the roles of A and B. So neither GPIO is purely
"pulse" or purely "direction".

### AM26C32 #1 (Left Knee) $\rightarrow$ ESP32 — PCNT Unit 0

| AM26C32 #1 Pin | Signal | ESP32 GPIO |
|---|---|---|
| **Pin 3** (`1Y`) | Channel A TTL | GPIO 34 (input-only) |
| **Pin 5** (`2Y`) | Channel B TTL | GPIO 35 (input-only) |

### AM26C32 #2 (Right Knee) $\rightarrow$ ESP32 — PCNT Unit 1

| AM26C32 #2 Pin | Signal | ESP32 GPIO |
|---|---|---|
| **Pin 3** (`1Y`) | Channel A TTL | GPIO 32 |
| **Pin 5** (`2Y`) | Channel B TTL | GPIO 33 |

These GPIO numbers are mirrored in [`include/config.h`](../include/config.h).
If the physical wiring ends up different, edit that header only — no other
source file hardcodes a pin number.

---

## 5. Power & Enable Configuration

Both AM26C32 ICs are configured identically. Note that the two enable pins
are **shared across all four receivers** (there is no per-receiver enable):

| AM26C32 Pin | Function | Connection |
|---|---|---|
| **Pin 16** (`VCC`) | Supply Voltage | +3.3V (from ESP32 3V3 pin) |
| **Pin 8** (`GND`) | Ground | Common Ground |
| **Pin 4** (`G`) | Active-**high** output enable | **+3.3V** (permanently enabled) |
| **Pin 12** (`G`, active-low) | Active-**low** output enable | **GND** (permanently enabled) |

Running the receiver from 3.3V (rather than 5V) is deliberate: the output
swing then matches the ESP32 logic level directly, with no divider needed.

> **Unused receivers (3 and 4):** leave inputs `3A`/`3B`/`4A`/`4B` and
> outputs `3Y`/`4Y` **unconnected**. The AM26C32 has an internal fail-safe
> that drives the output HIGH for open inputs, so floating them is safe.
> Do **not** tie the unused *outputs* (pins 11 and 13) to ground — that
> shorts a driven output.

---

## 6. Decoupling & Signal Integrity

* Place 100 nF ceramic capacitors directly between VCC (pin 16) and GND (pin 8) of each AM26C32, as close to the IC as possible.
* Use $120\,\Omega$ parallel termination resistors between $A$ and $\bar{A}$ (pin 2 ↔ pin 1), as well as $B$ and $\bar{B}$ (pin 6 ↔ pin 7), if cables exceed 1.5 meters.
* Employ star grounding to avoid ground loops between the battery, ESP32, and encoder shields.

---

## 7. Assembly Order

For the step-by-step breadboard build order (power rails, fuse, where each
component physically sits, soldering notes), see
[BREADBOARD_ASSEMBLY.md](BREADBOARD_ASSEMBLY.md).
