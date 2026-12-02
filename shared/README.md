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

Hardware-in-the-loop simulator so Module 2 (Desktop GUI) and Module 3
(Temporal Alignment) can be developed without physical ESP32 or encoder
hardware. It generates cyclical knee flexion kinematics with configurable
Gaussian noise and streams valid 28-byte binary packets over serial or TCP.

`build_packet()` uses the same struct format as `packet_parser.py`
(`<2sIIiiffH`) and reuses `PacketParser.compute_crc16()` so the two never
drift apart.

### `device_commands.py`

Codec for the commands a host sends to the firmware, so Module 2, the
built-in ESP32 simulator and the tests all speak one protocol.

- Single-byte commands `Z` / `S` / `P`, unchanged and without a terminator,
  so a host that only knows those keeps working.
- Settings lines (letter + value + newline) that change, while the device
  runs, the encoder settings `config.h` only supplies power-on defaults for:

  | Command | Example | Setting | Range |
  |---|---|---|---|
  | `R<hz>` | `R50` | Telemetry stream rate | 1–200 Hz |
  | `F<ns>` | `F1000` | PCNT glitch filter width, 0 = off | 0–10000 ns |
  | `G<ratio>` | `G2.0` | Knee angle per encoder shaft angle | 0.1–10.0 |
  | `D<l>,<r>` | `D1,-1` | Counting direction per encoder | ±1 |
  | `C<0\|1>` | `C1` | Clamp the angle to 0–180° | 0 or 1 |

- `build_*()` refuses an out-of-range value before it reaches the serial
  link; `parse()` is the inverse for the command families and value limits
  enforced by the firmware's C parser in `main.c`
  (`handle_config_line`). The host and firmware parsers differ on some
  malformed lines: the host rejects trailing characters that the firmware
  numeric parser may accept.
- Nothing is written to the ESP32's flash: a power cycle restores the
  `config.h` defaults.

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

The generator streams packets until interrupted with Ctrl+C:

```bash
# Synthetic 50 Hz squat generator over local TCP socket
python shared/synthetic_data_generator.py --tcp 127.0.0.1:9000 --hz 50 --noise 0.3

# Synthetic generator over virtual serial port
python shared/synthetic_data_generator.py --port COM_VIRTUAL --hz 50
```

Tests for everything in this folder live in
[`../tests/shared/`](../tests/shared/) and need no hardware:

```bash
pytest tests/shared -v
```
