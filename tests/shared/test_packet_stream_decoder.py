"""Tests for shared.packet_parser.PacketStreamDecoder (byte-stream framing)."""

import struct

from shared.packet_parser import PacketParser, PacketStreamDecoder

_parser = PacketParser()


def make_packet(seq: int, left: float = 10.0, right: float = 20.0) -> bytes:
    body = struct.pack("<2sIIiiff", b"\xAA\x55", seq, seq * 20, seq, -seq, left, right)
    return body + struct.pack("<H", _parser.compute_crc16(body))


def test_whole_packets_in_one_chunk():
    dec = PacketStreamDecoder()
    pkts = dec.feed(make_packet(1) + make_packet(2) + make_packet(3))
    assert [p.sequence_number for p in pkts] == [1, 2, 3]
    assert dec.packets == 3 and dec.crc_errors == 0 and dec.bytes_discarded == 0


def test_packet_split_across_reads_byte_by_byte():
    dec = PacketStreamDecoder()
    stream = make_packet(7) + make_packet(8)
    out = []
    for b in stream:
        out += dec.feed(bytes([b]))
    assert [p.sequence_number for p in out] == [7, 8]
    assert dec.bytes_discarded == 0


def test_garbage_before_first_packet_is_skipped():
    dec = PacketStreamDecoder()
    pkts = dec.feed(b"\x01\x02\x03boot log\n" + make_packet(5))
    assert [p.sequence_number for p in pkts] == [5]
    assert dec.bytes_discarded == len(b"\x01\x02\x03boot log\n")


def test_corrupted_packet_is_rejected_and_stream_resyncs():
    bad = bytearray(make_packet(2))
    bad[12] ^= 0xFF
    dec = PacketStreamDecoder()
    pkts = dec.feed(make_packet(1) + bytes(bad) + make_packet(3))
    assert [p.sequence_number for p in pkts] == [1, 3]
    assert dec.crc_errors >= 1


def test_trailing_header_byte_is_kept():
    dec = PacketStreamDecoder()
    pkt = make_packet(9)
    assert dec.feed(b"\x00\x00" + pkt[:1]) == []
    assert [p.sequence_number for p in dec.feed(pkt[1:])] == [9]


def test_reset_clears_state():
    dec = PacketStreamDecoder()
    dec.feed(make_packet(1)[:10])
    dec.reset()
    assert dec.feed(make_packet(2)[10:]) == []
    assert dec.packets == 0
