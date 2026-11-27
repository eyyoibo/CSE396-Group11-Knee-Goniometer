/**
 * @file PacketStreamParser.test.ts
 * @brief Bayt akisi ayristiricisinin parcali veri, gurultu ve kayip testleri.
 */

import { encodePacket, TelemetryData } from '../packet';
import { PacketStreamParser } from '../PacketStreamParser';

const makeData = (seq: number): TelemetryData => ({
  sequenceNumber: seq,
  timestampMs: seq * 20,
  leftCount: seq * 10,
  rightCount: -seq * 10,
  leftAngle: seq / 2,
  rightAngle: -seq / 4,
});

const concat = (...parts: Uint8Array[]) => {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let offset = 0;
  parts.forEach((p) => {
    out.set(p, offset);
    offset += p.length;
  });
  return out;
};

const seqs = (packets: TelemetryData[]) => packets.map((p) => p.sequenceNumber);

describe('PacketStreamParser', () => {
  it('tek parca halinde gelen ardisik paketleri cozer', () => {
    const parser = new PacketStreamParser();
    const stream = concat(encodePacket(makeData(1)), encodePacket(makeData(2)), encodePacket(makeData(3)));
    expect(seqs(parser.push(stream))).toEqual([1, 2, 3]);
    expect(parser.getStats()).toEqual({ validPackets: 3, crcErrors: 0, discardedBytes: 0, lostPackets: 0 });
  });

  it('bayt bayt gelen veriyi birlestirir', () => {
    const parser = new PacketStreamParser();
    const stream = concat(encodePacket(makeData(1)), encodePacket(makeData(2)));
    const received: TelemetryData[] = [];
    stream.forEach((byte) => received.push(...parser.push(Uint8Array.of(byte))));
    expect(seqs(received)).toEqual([1, 2]);
  });

  it('paket sinirlarina uymayan parcalari dogru birlestirir', () => {
    const parser = new PacketStreamParser();
    const stream = concat(encodePacket(makeData(1)), encodePacket(makeData(2)), encodePacket(makeData(3)));
    const received = [
      ...parser.push(stream.subarray(0, 10)),
      ...parser.push(stream.subarray(10, 45)),
      ...parser.push(stream.subarray(45)),
    ];
    expect(seqs(received)).toEqual([1, 2, 3]);
  });

  it('baslangictaki cop baytlari atlayip senkron olur', () => {
    const parser = new PacketStreamParser();
    const garbage = Uint8Array.from([0x00, 0x13, 0xaa, 0x00, 0x55]);
    const packets = parser.push(concat(garbage, encodePacket(makeData(7))));
    expect(seqs(packets)).toEqual([7]);
    expect(parser.getStats().discardedBytes).toBe(garbage.length);
  });

  it('bozuk paketi atar ve sonraki paketle devam eder', () => {
    const parser = new PacketStreamParser();
    const broken = encodePacket(makeData(1));
    broken[15] ^= 0xff;
    const packets = parser.push(concat(broken, encodePacket(makeData(2))));
    expect(seqs(packets)).toEqual([2]);
    expect(parser.getStats().crcErrors).toBeGreaterThanOrEqual(1);
  });

  it('verinin icinde 0xAA 0x55 gecse bile yanlis senkron olmaz', () => {
    const parser = new PacketStreamParser();
    const tricky: TelemetryData = { ...makeData(1), leftCount: 0x55aa55aa };
    const packets = parser.push(concat(encodePacket(tricky), encodePacket(makeData(2))));
    expect(seqs(packets)).toEqual([1, 2]);
    expect(packets[0].leftCount).toBe(0x55aa55aa);
  });

  it('sira numarasi boslugundan kayip paketleri sayar', () => {
    const parser = new PacketStreamParser();
    parser.push(concat(encodePacket(makeData(1)), encodePacket(makeData(2)), encodePacket(makeData(6))));
    expect(parser.getStats().lostPackets).toBe(3);
  });

  it('cihaz yeniden baslarsa (sira numarasi kuculurse) kayip saymaz', () => {
    const parser = new PacketStreamParser();
    parser.push(concat(encodePacket(makeData(500)), encodePacket(makeData(0)), encodePacket(makeData(1))));
    expect(parser.getStats().lostPackets).toBe(0);
  });

  it('reset tamponu ve istatistikleri temizler', () => {
    const parser = new PacketStreamParser();
    parser.push(encodePacket(makeData(1)).subarray(0, 20));
    parser.reset();
    expect(parser.push(encodePacket(makeData(2)))).toHaveLength(1);
    expect(parser.getStats().validPackets).toBe(1);
  });
});
