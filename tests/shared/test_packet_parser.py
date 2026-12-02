"""
Unit Tests for Telemetry PacketParser

Tests binary packet parsing, CRC16 verification, frame alignment, and error rejection.
"""

import struct

import pytest

from shared.packet_parser import PacketParser, TelemetryPacket


def _build_packet(
    sequence_number: int = 1,
    timestamp_ms: int = 1000,
    left_count: int = 0,
    right_count: int = 0,
    left_angle: float = 0.0,
    right_angle: float = 0.0,
    header: bytes = b"\xAA\x55",
) -> bytes:
    """Build a packet using the wire format and a valid CRC."""
    body = struct.pack(
        "<2sIIiiff",
        header,
        sequence_number,
        timestamp_ms,
        left_count,
        right_count,
        left_angle,
        right_angle,
    )
    crc = PacketParser().compute_crc16(body)
    return body + struct.pack("<H", crc)


class TestPacketParser:
    """Test suite for PacketParser class."""

    def setup_method(self) -> None:
        """Initialize parser instance before each test."""
        self.parser = PacketParser()

    def test_valid_packet_parsing(self) -> None:
        """Verify that every field in a well-formed packet is parsed correctly."""
        raw_data = _build_packet(
            sequence_number=42,
            timestamp_ms=123456,
            left_count=-120,
            right_count=345,
            left_angle=12.5,
            right_angle=98.75,
        )

        packet = self.parser.parse(raw_data)

        assert isinstance(packet, TelemetryPacket)
        assert packet.sequence_number == 42
        assert packet.timestamp_ms == 123456
        assert packet.left_count == -120
        assert packet.right_count == 345
        assert packet.left_angle == pytest.approx(12.5)
        assert packet.right_angle == pytest.approx(98.75)

    def test_invalid_header_rejected(self) -> None:
        """Reject packets with an invalid magic header."""
        raw_data = _build_packet(header=b"\xBB\xCC")

        assert self.parser.parse(raw_data) is None

    def test_invalid_crc_rejected(self) -> None:
        """Reject packets whose payload no longer matches the original CRC."""
        raw_data = bytearray(_build_packet())
        raw_data[10] ^= 0x01

        assert self.parser.parse(bytes(raw_data)) is None

    def test_short_packet_rejected(self) -> None:
        """Reject packets that are shorter or longer than the specified frame size."""
        raw_data = _build_packet()

        assert self.parser.parse(raw_data[:27]) is None
        assert self.parser.parse(raw_data + b"\x00") is None

    def test_find_packet_start_in_buffer(self) -> None:
        """Locate a packet after leading noise and return -1 when no header exists."""
        raw_data = _build_packet()
        leading_noise = b"\x00\x01\x02"

        assert self.parser.find_packet_start(leading_noise + raw_data) == len(leading_noise)
        assert self.parser.find_packet_start(b"\x00\x01\x02\x03") == -1

    def test_angle_values_in_range(self) -> None:
        """Accept angles from 0 to 180 degrees and reject impossible angles."""
        for angle in (0.0, 90.0, 180.0):
            raw_data = _build_packet(left_angle=angle, right_angle=angle)
            packet = self.parser.parse(raw_data)

            assert isinstance(packet, TelemetryPacket)
            assert packet.left_angle == pytest.approx(angle)
            assert packet.right_angle == pytest.approx(angle)
            assert self.parser.validate_packet(raw_data)

        impossible_angle = _build_packet(left_angle=400.0, right_angle=10.0)
        assert not self.parser.validate_packet(impossible_angle)

    def test_compute_crc16_check_value(self) -> None:
        """Verify the standard CRC-16/CCITT-FALSE check value."""
        assert self.parser.compute_crc16(b"123456789") == 0x29B1


class TestAngleSanityBounds:
    """validate_packet() accepts unclamped angles but rejects impossible ones."""

    def test_negative_hyperextension_angle_is_valid(self) -> None:
        assert PacketParser().validate_packet(_build_packet(left_angle=-2.5, right_angle=45.0))

    def test_angle_beyond_one_revolution_is_rejected(self) -> None:
        assert not PacketParser().validate_packet(_build_packet(left_angle=400.0, right_angle=10.0))

    def test_nan_angle_is_rejected(self) -> None:
        assert not PacketParser().validate_packet(
            _build_packet(left_angle=float("nan"), right_angle=10.0)
        )
