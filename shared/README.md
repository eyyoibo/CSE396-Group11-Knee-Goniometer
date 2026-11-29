# Shared Utilities & Cross-Module Tools

This directory contains cross-cutting utilities, data schemas, and hardware-free simulation tools utilized across all modules.

---

## 1. Components

### `packet_parser.py`
High-throughput binary packet parser for unpacking and verifying the 28-byte hardware telemetry frame streamed by the ESP32.
- Scans continuous byte streams for magic header `0xAA 0x55`
- Unpacks little-endian C struct payload
- Computes and verifies CRC-16/CCITT checksum integrity
- Returns typed `TelemetryPacket` instances

### `synthetic_data_generator.py`

> **Status: scaffold, not yet functional.** Every method currently raises
> `NotImplementedError`; the CLI parses its arguments and exits. Completing it
> is tracked in [issue #21](https://github.com/eyyoibo/CSE396-Group11-Knee-Goniometer/issues/21).

Intended as a hardware-in-the-loop simulator so Module 2 (Desktop GUI) and
Module 3 (Temporal Alignment) can be developed without physical ESP32 or
encoder hardware. Planned behaviour:
- Generate realistic cyclical knee flexion kinematics (simulated squat motion)
- Add configurable Gaussian noise
- Transmit valid 28-byte binary packets via virtual COM ports or local TCP
  sockets (`127.0.0.1:9000`) at 50 Hz

When implementing `build_packet()`, use the same struct format as
`packet_parser.py` (`<2sIIiiffH`) and reuse `PacketParser.compute_crc16()`
so the two never drift apart.

---

## 2. Packet Layout

Single source of truth: `module1_hardware_encoder/include/telemetry_packet.h`.
All multi-byte fields are little-endian.

| Offset | Field | Type |
|---:|---|---|
| 0 | `header` (`0xAA 0x55`) | uint8[2] |
| 2 | `seq_num` | uint32 |
| 6 | `timestamp_ms` | uint32 |
| 10 | `left_count` | int32 |
| 14 | `right_count` | int32 |
| 18 | `left_angle` | float32 |
| 22 | `right_angle` | float32 |
| 26 | `crc16` (CCITT-FALSE, poly `0x1021`, init `0xFFFF`, over bytes 0–25) | uint16 |

---

## 3. Usage Examples

These are the target invocations once issue #21 is complete — they do not
stream data yet:

```bash
# Synthetic 50 Hz squat generator over local TCP socket
python shared/synthetic_data_generator.py --tcp 127.0.0.1:9000 --hz 50 --noise 0.3

# Synthetic generator over virtual serial port
python shared/synthetic_data_generator.py --port COM_VIRTUAL --hz 50
```

`packet_parser.py` is fully implemented and covered by
`tests/test_packet_parser.py`, so it can be used today.
