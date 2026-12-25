/**
 * @file packet.test.ts
 * @brief Tests for decoding and encoding the 28-byte packet.
 *
 * GOLDEN_PACKET was generated with Python, independently of the app:
 *   body = struct.pack('<2sIIiiff', b'\xAA\x55', 1234, 56789, 2500, -1000, 45.0, -18.0)
 *   pkt  = body + struct.pack('<H', binascii.crc_hqx(body, 0xFFFF))
 * This verifies both the byte layout and the CRC against an external
 * source that follows the same rules as the firmware's C struct.
 */

import { encodePacket, TelemetryData } from '../packet';
import { PacketStreamParser } from '../PacketStreamParser';

const GOLDEN_PACKET = Uint8Array.from([
  0xaa, 0x55, 0xd2, 0x04, 0x00, 0x00, 0xd5, 0xdd, 0x00, 0x00, 0xc4, 0x09, 0x00, 0x00,
  0x18, 0xfc, 0xff, 0xff, 0x00, 0x00, 0x34, 0x42, 0x00, 0x00, 0x90, 0xc1, 0x5f, 0x37,
]);

const GOLDEN_DATA: TelemetryData = {
  sequenceNumber: 1234,
  timestampMs: 56789,
  leftCount: 2500,
  rightCount: -1000,
  leftAngle: 45.0,
  rightAngle: -18.0,
};

/** Decodes bytes with a new parser. */
const decode = (bytes: Uint8Array) => {
  const parser = new PacketStreamParser();
  return { packets: parser.push(bytes), stats: parser.getStats() };
};

describe('decoding', () => {
  it('decodes the golden packet generated with Python', () => {
    expect(decode(GOLDEN_PACKET).packets).toEqual([GOLDEN_DATA]);
  });

  it('waits for a packet that is not complete', () => {
    expect(decode(GOLDEN_PACKET.subarray(0, 27))).toEqual({
      packets: [], stats: { validPackets: 0, crcErrors: 0, discardedBytes: 0, lostPackets: 0 },
    });
  });

  it('rejects a wrong header', () => {
    const bytes = GOLDEN_PACKET.slice();
    bytes[1] = 0x56;
    const { packets, stats } = decode(bytes);
    expect(packets).toEqual([]);
    expect(stats).toMatchObject({ validPackets: 0, crcErrors: 0 });
    expect(stats.discardedBytes).toBeGreaterThan(0);
  });

  it('detects corrupted data via the CRC', () => {
    const bytes = GOLDEN_PACKET.slice();
    bytes[20] ^= 0x10; // touch the left angle field
    expect(decode(bytes)).toMatchObject({ packets: [], stats: { crcErrors: 1 } });
  });

  it('detects a corrupted CRC field', () => {
    const bytes = GOLDEN_PACKET.slice();
    bytes[27] ^= 0xff;
    expect(decode(bytes)).toMatchObject({ packets: [], stats: { crcErrors: 1 } });
  });

  it('decodes correctly when given a subarray of a larger buffer', () => {
    const big = new Uint8Array(40);
    big.set(GOLDEN_PACKET, 7);
    expect(decode(big.subarray(7, 35)).packets).toEqual([GOLDEN_DATA]);
  });
});

describe('encodePacket', () => {
  it('produces output byte-identical to the golden packet', () => {
    expect(Array.from(encodePacket(GOLDEN_DATA))).toEqual(Array.from(GOLDEN_PACKET));
  });

  it('encode -> parse round trip preserves the values', () => {
    const data: TelemetryData = {
      sequenceNumber: 0xffffffff,
      timestampMs: 4_000_000_000,
      leftCount: -2_000_000_000,
      rightCount: 2_000_000_000,
      leftAngle: 87.3,
      rightAngle: -0.25,
    };
    expect(decode(encodePacket(data)).packets).toEqual([{
      ...data,
      // values rounded to float32 precision
      leftAngle: Math.fround(87.3),
      rightAngle: -0.25,
    }]);
  });
});
