/**
 * @file packet.test.ts
 * @brief 28 baytlik paket cozumleme ve olusturma testleri.
 *
 * GOLDEN_PACKET, uygulamadan bagimsiz olarak Python ile uretilmistir:
 *   body = struct.pack('<2sIIiiff', b'\xAA\x55', 1234, 56789, 2500, -1000, 45.0, -18.0)
 *   pkt  = body + struct.pack('<H', binascii.crc_hqx(body, 0xFFFF))
 * Boylece hem bayt duzeni hem CRC, firmware'deki C struct'i ile ayni
 * kurallara gore dis bir kaynaktan dogrulanir.
 */

import { encodePacket, parsePacket, TelemetryData } from '../packet';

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

describe('parsePacket', () => {
  it('Python ile uretilen altin paketi dogru cozer', () => {
    expect(parsePacket(GOLDEN_PACKET)).toEqual({ ok: true, packet: GOLDEN_DATA });
  });

  it('yanlis uzunlugu reddeder', () => {
    expect(parsePacket(GOLDEN_PACKET.subarray(0, 27))).toEqual({ ok: false, error: 'length' });
  });

  it('yanlis basligi reddeder', () => {
    const bytes = GOLDEN_PACKET.slice();
    bytes[1] = 0x56;
    expect(parsePacket(bytes)).toEqual({ ok: false, error: 'header' });
  });

  it('bozulmus veriyi CRC ile yakalar', () => {
    const bytes = GOLDEN_PACKET.slice();
    bytes[20] ^= 0x10; // sol aci alanina dokun
    expect(parsePacket(bytes)).toEqual({ ok: false, error: 'crc' });
  });

  it('bozulmus CRC alanini yakalar', () => {
    const bytes = GOLDEN_PACKET.slice();
    bytes[27] ^= 0xff;
    expect(parsePacket(bytes)).toEqual({ ok: false, error: 'crc' });
  });

  it('daha buyuk bir tamponun parcasi (subarray) olsa da dogru cozer', () => {
    const big = new Uint8Array(40);
    big.set(GOLDEN_PACKET, 7);
    expect(parsePacket(big.subarray(7, 35))).toEqual({ ok: true, packet: GOLDEN_DATA });
  });
});

describe('encodePacket', () => {
  it('altin paketle bayt bayt ayni ciktiyi uretir', () => {
    expect(Array.from(encodePacket(GOLDEN_DATA))).toEqual(Array.from(GOLDEN_PACKET));
  });

  it('encode -> parse gidis-donusu degerleri korur', () => {
    const data: TelemetryData = {
      sequenceNumber: 0xffffffff,
      timestampMs: 4_000_000_000,
      leftCount: -2_000_000_000,
      rightCount: 2_000_000_000,
      leftAngle: 87.3,
      rightAngle: -0.25,
    };
    const result = parsePacket(encodePacket(data));
    expect(result.ok).toBe(true);
    if (result.ok) {
      expect(result.packet).toEqual({
        ...data,
        // float32 hassasiyetine yuvarlanmis degerler
        leftAngle: Math.fround(87.3),
        rightAngle: -0.25,
      });
    }
  });
});
