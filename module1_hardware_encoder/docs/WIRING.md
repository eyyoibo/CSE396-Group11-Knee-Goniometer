# Hardware Wiring Guide

> Dual-Encoder Knee Goniometer — one encoder per knee, one AM26LV32 differential receiver, ESP32 pinout

## 1. Overview

Each knee carries one Autonics E60H20-5000-6-L-5 incremental encoder. Its
line-driver (RS-422) outputs are differential pairs ($A, \bar{A}, B, \bar{B}$)
that cannot be connected directly to the ESP32 GPIOs. A single **AM26LV32**
quad differential line receiver converts all four pairs (two per encoder)
into single-ended 3.3 V logic for the ESP32 hardware Pulse Counter (PCNT)
peripherals.

> **Why AM26LV32 and not AM26C32 / AM26LS32:** the receiver is powered from
> the ESP32's 3.3 V rail so that its outputs are directly 3.3 V logic.
> The AM26LV32 is specified for 3.3 V operation and accepts the encoders'
> 5 V differential signals. The AM26C32 and AM26LS32 are 5 V parts
> (V<sub>CC</sub> 4.5–5.5 V); powered from 3.3 V they run outside their
> specification, and powered from 5 V their outputs would be 5 V, which
> the ESP32 inputs do not tolerate.
>
> The AM26LV32 is only available in SMD packages (SOIC-16). Solder it onto a
> SOIC-16 → DIP-16 adapter board; the pin numbers below are then the same on
> the adapter's DIP pins.

---

## 2. AM26LV32 Pin Reference (SOIC-16, top view)

> **Read this table before wiring anything.** The pin order is not
> sequential per receiver — pin 4 and pin 12 are the shared output enables,
> and the outputs (`1Y`, `2Y`, …) are interleaved with the inputs.

```text
          ┌───────∪───────┐
   1B   1 │               │ 16  VCC
   1A   2 │               │ 15  4B
   1Y   3 │   AM26LV32    │ 14  4A
   G    4 │               │ 13  4Y
   2Y   5 │   (top view)  │ 12  G̅ (active-low enable)
   2A   6 │               │ 11  3Y
   2B   7 │               │ 10  3A
   GND  8 │               │  9  3B
          └───────────────┘
```

| Receiver | Non-Inverting Input (A) | Inverting Input (B) | Output (Y) | Used for |
|---|---|---|---|---|
| **1** | Pin 2 (`1A`) | Pin 1 (`1B`) | Pin 3 (`1Y`) | Left knee, channel A |
| **2** | Pin 6 (`2A`) | Pin 7 (`2B`) | Pin 5 (`2Y`) | Left knee, channel B |
| **3** | Pin 10 (`3A`) | Pin 9 (`3B`) | Pin 11 (`3Y`) | Right knee, channel A |
| **4** | Pin 14 (`4A`) | Pin 15 (`4B`) | Pin 13 (`4Y`) | Right knee, channel B |

All four receivers are used, so no pin of the chip is left unconnected.

Output logic: $Y$ is HIGH when $V_A - V_B > V_{th}$, so the encoder's
non-inverted lead goes to the **A** input and the inverted lead to the
**B** input. Swapping the two leads of a pair does not damage anything; it
only inverts that channel, which reverses the counting direction of that
encoder (fix it with `*_ENCODER_DIRECTION` in `include/config.h`).

---

## 3. Encoder $\rightarrow$ AM26LV32

| Encoder lead | Signal | Left knee → pin | Right knee → pin |
|---|---|---|---|
| **A** | Channel A (non-inverted) | **Pin 2** (`1A`) | **Pin 10** (`3A`) |
| **A̅** | Channel A (inverted) | **Pin 1** (`1B`) | **Pin 9** (`3B`) |
| **B** | Channel B (non-inverted) | **Pin 6** (`2A`) | **Pin 14** (`4A`) |
| **B̅** | Channel B (inverted) | **Pin 7** (`2B`) | **Pin 15** (`4B`) |
| **+V** | Encoder supply | 5 V encoder line (after the PTC, see section 5) | same |
| **0 V** | Ground | Common GND | Common GND |
| **Shield** | Cable shield | GND, at the electronics box end only | same |
| **Z, Z̅** | Index | Not used — insulate both leads | same |

Check the wire colours against the label on your encoder cable; Autonics
colour codes differ between product variants.

---

## 4. AM26LV32 $\rightarrow$ ESP32 GPIO

With 4x quadrature decoding both GPIOs of a pair act as *both* an edge
input and a level (direction) input — the ESP32 PCNT unit uses two
channels that swap the roles of A and B. So neither GPIO is purely
"pulse" or purely "direction".

| AM26LV32 pin | Signal | ESP32 GPIO | PCNT unit |
|---|---|---|---|
| **Pin 3** (`1Y`) | Left knee, channel A | **GPIO 18** | Unit 0 |
| **Pin 5** (`2Y`) | Left knee, channel B | **GPIO 19** | Unit 0 |
| **Pin 11** (`3Y`) | Right knee, channel A | **GPIO 22** | Unit 1 |
| **Pin 13** (`4Y`) | Right knee, channel B | **GPIO 23** | Unit 1 |

These GPIO numbers are mirrored in [`include/config.h`](../include/config.h).
If the physical wiring ends up different, edit that header only — no other
source file hardcodes a pin number. Do not insert resistors or RC filters
between the receiver outputs and the GPIOs: the receiver drives the lines
itself, and an RC filter would smear the ~14 kHz signal during fast flexion.

---

## 5. Power & Enable Configuration

### AM26LV32

| AM26LV32 pin | Function | Connection |
|---|---|---|
| **Pin 16** (`VCC`) | Supply voltage | **+3.3 V** (ESP32 3V3 pin) |
| **Pin 8** (`GND`) | Ground | Common GND |
| **Pin 4** (`G`) | Active-**high** output enable | **+3.3 V** (permanently enabled) |
| **Pin 12** (`G̅`) | Active-**low** output enable | **GND** (permanently enabled) |

The two enable pins are shared by all four receivers; if either is left
floating the outputs may not switch.

### Battery and power chain

```text
18650 cell (+) ── 2 A fuse ── TP4056 B+      TP4056 OUT+ ── switch ── MT3608 IN+
18650 cell (−) ────────────── TP4056 B−      TP4056 OUT− ──────────── MT3608 IN−

MT3608 OUT (set to 5.00 V) ──┬───────────────────── ESP32 VIN
                             ├── 100 µF ── GND
                             └── 0.5 A PTC ──────── encoder +V (both knees)
ESP32 3V3 ─────────────────────────────────────── AM26LV32 pins 16 and 4
```

* **Fuse (2 A, 5×20 mm glass):** as close to the cell's positive terminal as
  possible, in front of the TP4056, so every part after the cell is protected.
* **PTC (0.5 A, resettable, optional):** protects the 5 V rail from a short in
  the encoder cables, which run down both legs and flex with every step.
  Without a PTC, connect the encoder +V leads to the 5 V rail through a
  jumper so the PTC can be added later; a cable short then blows the 2 A
  fuse instead.
* **MT3608:** adjust its trimmer to 5.00 V **before** connecting the ESP32 or
  the encoders — out of the box it may output 9–12 V.

---

## 6. Decoupling & Signal Integrity

* Place a 100 nF ceramic capacitor directly between VCC (pin 16) and GND
  (pin 8) of the AM26LV32, as close to the IC as possible.
* Place a 100 µF electrolytic capacitor across the 5 V rail at the MT3608
  output and one near ESP32 VIN to absorb Bluetooth transmit current peaks.
* Run each differential pair (A with A̅, B with B̅) together in the cable,
  twisted if possible. With the ~1 m cable from each knee to the waist box,
  no termination resistor is needed; consider $120\,\Omega$ across each pair
  only for cables longer than about 1.5 m.
* Use a single common ground: battery, ESP32, receiver and encoder 0 V leads
  meet at one GND point.

---

## 7. Assembly Order

For the step-by-step breadboard build order (power rails, fuse, where each
component physically sits, soldering notes), see
[BREADBOARD_ASSEMBLY.md](BREADBOARD_ASSEMBLY.md).
