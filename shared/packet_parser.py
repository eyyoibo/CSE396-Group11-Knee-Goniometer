"""
Telemetry Packet Parser Module

Decodes and validates 28-byte packed binary telemetry frames
streamed by the ESP32 firmware over Bluetooth Classic SPP.

Frame Specification:
    Header(2B) + SeqNum(4B) + Timestamp(4B) + LeftCount(4B) +
    RightCount(4B) + LeftAngle(4B) + RightAngle(4B) + CRC16(2B)
    = 28 Bytes Total

The work is done by libkg (core/src/protocol.c); this module only converts
between Python and C types (see shared/libkg.py).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
from dataclasses import dataclass
from typing import List, Optional

try:
    from shared import libkg
except ModuleNotFoundError:  # run from inside shared/
    import libkg  # type: ignore[no-redef]

PACKET_HEADER = bytes([0xAA, 0x55])
PACKET_SIZE = 28
STRUCT_FORMAT = "<2sIIiiffH"


class _Packet(ctypes.Structure):
    """kg_packet_t"""
    _fields_ = [("seq", ctypes.c_uint32), ("timestamp_ms", ctypes.c_uint32),
                ("left_count", ctypes.c_int32), ("right_count", ctypes.c_int32),
                ("left_angle", ctypes.c_float), ("right_angle", ctypes.c_float)]


class _Decoder(ctypes.Structure):
    """kg_stream_decoder_t"""
    _fields_ = [("packets", ctypes.c_uint64), ("crc_errors", ctypes.c_uint64),
                ("bytes_discarded", ctypes.c_uint64), ("length", ctypes.c_size_t),
                ("buffer", ctypes.c_uint8 * PACKET_SIZE)]


_crc16 = libkg.function("compute_crc16", ctypes.c_uint16, ctypes.c_char_p, ctypes.c_size_t)
_decode = libkg.function("kg_packet_decode", ctypes.c_int, ctypes.c_char_p, ctypes.c_size_t,
                         ctypes.POINTER(_Packet))
_is_plausible = libkg.function("kg_packet_is_plausible", ctypes.c_bool, ctypes.POINTER(_Packet))
_find_header = libkg.function("kg_packet_find_header", ctypes.c_ssize_t, ctypes.c_char_p,
                              ctypes.c_size_t)
_reset = libkg.function("kg_stream_decoder_reset", None, ctypes.POINTER(_Decoder))
_feed = libkg.function("kg_stream_decoder_feed", ctypes.c_size_t, ctypes.POINTER(_Decoder),
                       ctypes.c_char_p, ctypes.c_size_t, ctypes.POINTER(_Packet),
                       ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t))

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


def _to_python(raw: _Packet) -> TelemetryPacket:
    return TelemetryPacket(raw.seq, raw.timestamp_ms, raw.left_count, raw.right_count,
                           raw.left_angle, raw.right_angle)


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
        raw = self._decode_raw(raw_data)
        return None if raw is None else _to_python(raw)

    @staticmethod
    def _decode_raw(raw_data: bytes) -> Optional[_Packet]:
        raw = _Packet()
        status = _decode(bytes(raw_data), len(raw_data), ctypes.byref(raw))
        return raw if status == libkg.KG_OK else None

    def find_packet_start(self, buffer: bytes) -> int:
        """
        Scans a byte buffer for the magic header sequence (0xAA 0x55).

        Returns:
            Start index of header if found, -1 otherwise.
        """
        return _find_header(bytes(buffer), len(buffer))

    def compute_crc16(self, data: bytes) -> int:
        """
        Computes standard CRC-16/CCITT checksum over input bytes.
        """
        return _crc16(bytes(data), len(data))

    def validate_packet(self, raw_data: bytes) -> bool:
        """
        Returns True if raw data satisfies packet formatting and sanity bounds.

        The firmware no longer clamps angles to [0, 180] by default
        (ANGLE_CLAMP_ENABLE in module1_hardware_encoder/include/config.h),
        so small negative angles from hyperextension or zero drift are
        valid data. Only non-finite values or angles beyond one full encoder
        revolution (physically impossible for a knee) are rejected.
        """
        raw = self._decode_raw(raw_data)
        return raw is not None and _is_plausible(ctypes.byref(raw))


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
        """``parser`` is unused: libkg does the parsing. Kept for existing callers."""
        self._decoder = _Decoder()
        self.reset()

    @property
    def packets(self) -> int:
        return self._decoder.packets

    @property
    def crc_errors(self) -> int:
        return self._decoder.crc_errors

    @property
    def bytes_discarded(self) -> int:
        return self._decoder.bytes_discarded

    def reset(self) -> None:
        """Clears the buffer and all counters."""
        _reset(ctypes.byref(self._decoder))

    def feed(self, data: bytes) -> List[TelemetryPacket]:
        """
        Adds received bytes and returns every complete, valid packet found.
        """
        capacity = len(data) // PACKET_SIZE + 1  # enough to use all of data in one call
        out = (_Packet * capacity)()
        consumed = ctypes.c_size_t()
        count = _feed(ctypes.byref(self._decoder), bytes(data), len(data), out, capacity,
                      ctypes.byref(consumed))
        return [_to_python(out[i]) for i in range(count)]
