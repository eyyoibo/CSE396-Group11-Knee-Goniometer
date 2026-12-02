---
title: "[M1] Differential Line Receiver Circuit Design and Interfacing"
labels: ["module-1", "hardware", "priority-high"]
milestone: "M1-Hardware Prototype"
assignees: ["Ibrahim Halil Dogan", "Mert Canoglu"]
---

## 📌 Task Description
Long wiring harness runs from the rotary encoders carry differential quadrature signals ($A, \bar{A}, B, \bar{B}$) that are susceptible to ambient electromagnetic interference (EMI). Design and interface an intermediate signal conditioning circuit using a single **AM26LV32** 3.3 V quad differential line receiver (AM26C32/AM26LS32 are 5 V parts and are not suitable at 3.3 V) to reject common-mode noise and safely convert encoder pulses to ESP32-compatible 3.3V CMOS logic levels.

## 🎯 Acceptance Criteria
- [ ] Connect left and right encoder differential pairs to the four AM26LV32 receivers (120-ohm termination only for cables longer than ~1.5 m). The intended wiring is documented in `module1_hardware_encoder/docs/WIRING.md`; the physical circuit is unverified. (needs bench validation)
- [ ] Verify using a multimeter and oscilloscope that receiver outputs strictly do not exceed 3.3V logic level. (needs bench validation)
- [ ] Establish a single-point star ground connecting ESP32 GND and encoder power ground to prevent ground loops. The wiring guide describes a common ground, but the assembled circuit has not been verified. (needs bench validation)
- [ ] Document complete schematic, resistor values, and pin mapping table in `module1_hardware_encoder/docs/WIRING.md`. The file has wiring and pin tables, but not a complete schematic and resistor-values table.

## 📋 Subtasks
- [ ] Solder prototype circuit on perforated prototyping board.
- [ ] Verify 90° phase shift between A and B channels during rapid manual rotation using a logic analyzer.
- [ ] Layout packaging enclosure for secure waist-belt mounting during athletic movements.
