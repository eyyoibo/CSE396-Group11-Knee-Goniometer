---
title: "[M2] Bluetooth Serial Receiver QThread and Packet Demuxer"
labels: ["module-2", "software", "priority-high"]
milestone: "M2-Desktop MVP"
assignees: ["Cem Baygin", "Mertalp Ovali"]
---

## 📌 Task Description
Prevent PyQt6 main event loop starvation by implementing a dedicated background worker thread (`QThread`) that continuously reads, validates, and decodes 50 Hz binary telemetry packets arriving over the Bluetooth SPP virtual serial port.

## 🎯 Acceptance Criteria
- [x] Non-blocking byte reads using `pyserial` from the selected serial port. Reads run in the receiver `QThread` with a finite timeout in `module2_interface_rmse/src/bluetooth_receiver.py`.
- [x] Frame synchronizer: locate `0xAA 0x55` header in circular buffer and parse 28-byte packet via `shared/packet_parser.py`. The stream decoder and receiver are in `shared/packet_parser.py` and `module2_interface_rmse/src/bluetooth_receiver.py`.
- [ ] Detect and log CRC16 checksum corruptions and sequence number gaps (packet drop rate). CRC errors and sequence gaps are counted and shown, but not logged, in `module2_interface_rmse/src/bluetooth_receiver.py` and `module2_interface_rmse/src/link_stats.py`.
- [ ] Emit Qt signal `new_packet_received(TelemetryPacket)` for every successfully validated frame. The receiver emits `packet_received(dict)` instead in `module2_interface_rmse/src/bluetooth_receiver.py`.
- [ ] Handle unexpected device disconnection gracefully without crashing the UI, emitting an error signal and entering safe reconnect state. Disconnect is surfaced to the UI, but automatic reconnect is not implemented in `module2_interface_rmse/src/bluetooth_receiver.py`.

## 📋 Subtasks
- [ ] Implement `run()` polling loop in `module2_interface_rmse/src/bluetooth_receiver.py`.
- [ ] Test 50 Hz streaming stability using the synthetic data generator.
