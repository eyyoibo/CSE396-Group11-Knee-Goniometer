---
title: "[M1] Bluetooth Classic SPP Telemetry Layer and Z/S/P State Machine"
labels: ["module-1", "software", "priority-high"]
milestone: "M1-Hardware Prototype"
assignees: ["Ibrahim Halil Dogan", "Mert Canoglu"]
---

## 📌 Task Description
Implement a Bluetooth Classic Serial Port Profile (SPP / RFCOMM) server on the ESP32. Transmit 28-byte binary telemetry packets at a deterministic 50 Hz rate and process single-byte incoming ASCII commands (`Z`, `S`, `P`) from desktop and mobile hosts inside a deterministic FreeRTOS state machine.

## 🎯 Acceptance Criteria
- [x] Initialize SPP server with advertising name `ESP32_GONIOMETER` using ESP-IDF `esp_spp_api.h` and `esp_bt_main.h`. Initialization and device naming are in `module1_hardware_encoder/src/main.c::bluetooth_spp_init()`.
- [x] Run a periodic FreeRTOS timer task at 20 ms intervals ($50\text{ Hz}$) to assemble and transmit 28-byte binary packets. The default task period and packet builder are in `module1_hardware_encoder/src/main.c::telemetry_task()`.
- [ ] Maintain an average transmission rate $\ge 48\text{ Hz}$ with $<1\%$ packet loss over a continuous 5-minute stress test. (needs bench validation)
- [x] Implement ASCII command handler:
  - `'Z'`: Reset cumulative encoder offset to zero (re-calibration baseline).
  - `'S'`: Start/resume telemetry streaming (`STATE_STREAMING`).
  - `'P'`: Pause telemetry streaming (returns to `STATE_IDLE`).
  The handlers are in `module1_hardware_encoder/src/main.c::feed_command_byte()`.

## 📋 Subtasks
- [ ] Implement `bluetooth_spp_init()` and `send_telemetry_packet()` in `module1_hardware_encoder/src/main.c`.
- [ ] Implement `compute_crc16()` (CRC-16/CCITT-FALSE) over the first 26 payload bytes in `module1_hardware_encoder/src/packet_core.c`.
- [ ] Implement auto-reconnect listening loop upon client Bluetooth disconnection.
