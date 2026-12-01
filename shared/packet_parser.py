"""
Telemetry Packet Parser Module

Decodes and validates 28-byte packed binary telemetry frames
streamed by the ESP32 firmware over Bluetooth Classic SPP.

Frame Specification:
    Header(2B) + SeqNum(4B) + Timestamp(4B) + LeftCount(4B) +
    RightCount(4B) + LeftAngle(4B) + RightAngle(4B) + CRC16(2B)
    = 28 Bytes Total

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
import struct
from dataclasses import dataclass
from typing import List, Optional

PACKET_HEADER = bytes([0xAA, 0x55])
PACKET_SIZE = 28
STRUCT_FORMAT = "<2sIIiiffH"

# Angles beyond one full revolution cannot come from a knee; anything larger
# indicates a corrupted frame that slipped past the CRC or a firmware bug.
ANGLE_SANITY_LIMIT_DEG = 360.0


@dataclass
class TelemetryPacket:
    """Represents an unpacked and validated telemetry frame."""
    sequence_number: int
    timestamp_ms: int
    left_count: int
    right_count: int
    left_angle: float
    right_angle: float


class PacketParser:
    """
    Parser and CRC-16 validator for binary hardware telemetry packets.
    """

    def parse(self, raw_data: bytes) -> Optional[TelemetryPacket]:
        """
        Unpacks and validates a 28-byte raw telemetry slice.

        Args:
            raw_data: 28-byte raw binary slice.

        Returns:
            TelemetryPacket instance if valid, None if malformed or CRC invalid.
        """
        if len(raw_data) != PACKET_SIZE:
            return None

        if raw_data[:2] != PACKET_HEADER:
            return None

        try:
            header, seq, ts, lc, rc, la, ra, crc = struct.unpack(STRUCT_FORMAT, raw_data)
        except struct.error:
            return None

        calculated_crc = self.compute_crc16(raw_data[:26])
        if calculated_crc != crc:
            return None

        return TelemetryPacket(
            sequence_number=seq,
            timestamp_ms=ts,
            left_count=lc,
            right_count=rc,
            left_angle=la,
            right_angle=ra,
        )

    def find_packet_start(self, buffer: bytes) -> int:
        """
        Scans a byte buffer for the magic header sequence (0xAA 0x55).

        Returns:
            Start index of header if found, -1 otherwise.
        """
        return buffer.find(PACKET_HEADER)

    def compute_crc16(self, data: bytes) -> int:
        """
        Computes standard CRC-16/CCITT checksum over input bytes.
        """
        crc = 0xFFFF
        for byte in data:
            crc ^= (byte << 8)
            for _ in range(8):
                if crc & 0x8000:
                    crc = ((crc << 1) ^ 0x1021) & 0xFFFF
                else:
                    crc = (crc << 1) & 0xFFFF
        return crc

    def validate_packet(self, raw_data: bytes) -> bool:
        """
        Returns True if raw data satisfies packet formatting and sanity bounds.

        The firmware no longer clamps angles to [0, 180] by default
        (ANGLE_CLAMP_ENABLE in module1_hardware_encoder/include/config.h),
        so small negative angles from hyperextension or zero drift are
        valid data. Only non-finite values or angles beyond one full encoder
        revolution (physically impossible for a knee) are rejected.
        """
        pkt = self.parse(raw_data)
        if pkt is None:
            return False
        return all(
            math.isfinite(angle) and abs(angle) <= ANGLE_SANITY_LIMIT_DEG
            for angle in (pkt.left_angle, pkt.right_angle)
        )


class PacketStreamDecoder:
    """
    Extracts telemetry packets from a continuous byte stream.

    Serial / Bluetooth SPP reads return arbitrary chunks: a packet can be
    split across reads, several packets can arrive at once, and after a
    connection starts or a byte is lost the stream may begin mid-packet.
    ``feed()`` buffers the bytes, searches for the 0xAA 0x55 header,
    validates each 28-byte candidate with the CRC and, when a candidate is
    corrupt, drops a single byte and searches again (resynchronisation).

    Counters (cumulative): ``packets``, ``crc_errors`` (28-byte candidates
    with a header but a bad CRC) and ``bytes_discarded`` (bytes skipped
    while searching for a valid packet).
    """

    def __init__(self, parser: Optional[PacketParser] = None) -> None:
        self._parser = parser or PacketParser()
        self._buffer = bytearray()
        self.packets = 0
        self.crc_errors = 0
        self.bytes_discarded = 0

    def reset(self) -> None:
        """Clears the buffer and all counters."""
        self._buffer.clear()
        self.packets = self.crc_errors = self.bytes_discarded = 0

    def feed(self, data: bytes) -> List[TelemetryPacket]:
        """
        Adds received bytes and returns every complete, valid packet found.
        """
        buf = self._buffer
        buf.extend(data)
        out: List[TelemetryPacket] = []
        while True:
            idx = buf.find(PACKET_HEADER)
            if idx < 0:
                # Keep a trailing 0xAA: it may be the first half of a header.
                keep = 1 if buf[-1:] == PACKET_HEADER[:1] else 0
                self.bytes_discarded += len(buf) - keep
                del buf[:len(buf) - keep]
                break
            if idx > 0:
                self.bytes_discarded += idx
                del buf[:idx]
            if len(buf) < PACKET_SIZE:
                break
            pkt = self._parser.parse(bytes(buf[:PACKET_SIZE]))
            if pkt is None:
                self.crc_errors += 1
                self.bytes_discarded += 1
                del buf[:1]
                continue
            del buf[:PACKET_SIZE]
            self.packets += 1
            out.append(pkt)
        return out
