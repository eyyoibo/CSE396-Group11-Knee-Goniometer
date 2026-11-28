/**
 * @file base64.test.ts
 * @brief Tests for the base64 helpers used on the Bluetooth link.
 */

import { encodePacket } from '../../protocol/packet';
import { base64ToBytes, bytesToBase64 } from '../base64';

const bytes = (...values: number[]) => Uint8Array.from(values);

describe('bytesToBase64', () => {
  it('matches the standard encoding, including padding', () => {
    expect(bytesToBase64(bytes())).toBe('');
    expect(bytesToBase64(bytes(0x53))).toBe('Uw==');
    expect(bytesToBase64(bytes(0x4d, 0x61))).toBe('TWE=');
    expect(bytesToBase64(bytes(0x4d, 0x61, 0x6e))).toBe('TWFu');
    expect(bytesToBase64(bytes(0xff, 0x00, 0xaa, 0x55))).toBe('/wCqVQ==');
  });
});

describe('base64ToBytes', () => {
  it('decodes standard base64 with and without padding', () => {
    expect(Array.from(base64ToBytes('TWFu'))).toEqual([0x4d, 0x61, 0x6e]);
    expect(Array.from(base64ToBytes('TWE='))).toEqual([0x4d, 0x61]);
    expect(Array.from(base64ToBytes('TWE'))).toEqual([0x4d, 0x61]);
    expect(Array.from(base64ToBytes(''))).toEqual([]);
  });

  it('ignores the line breaks that Android inserts every 76 characters', () => {
    expect(Array.from(base64ToBytes('/wCq\nVQ==\n'))).toEqual([0xff, 0x00, 0xaa, 0x55]);
  });

  it('round-trips a full telemetry packet', () => {
    const packet = encodePacket({
      sequenceNumber: 77,
      timestampMs: 1540,
      leftCount: -12,
      rightCount: 4000,
      leftAngle: -0.216,
      rightAngle: 72,
    });
    expect(Array.from(base64ToBytes(bytesToBase64(packet)))).toEqual(Array.from(packet));
  });

  it('rejects characters outside the base64 alphabet', () => {
    expect(() => base64ToBytes('TW*u')).toThrow('Invalid base64 character');
  });
});
