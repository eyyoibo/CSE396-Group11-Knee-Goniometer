/**
 * @file PacketStreamParser.test.ts
 * @brief Stream parser tests: chunked data, noise and packet loss.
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
  it('decodes consecutive packets that arrive in one chunk', () => {
    const parser = new PacketStreamParser();
    const stream = concat(encodePacket(makeData(1)), encodePacket(makeData(2)), encodePacket(makeData(3)));
    expect(seqs(parser.push(stream))).toEqual([1, 2, 3]);
    expect(parser.getStats()).toEqual({ validPackets: 3, crcErrors: 0, discardedBytes: 0, lostPackets: 0 });
  });

  it('reassembles data that arrives byte by byte', () => {
    const parser = new PacketStreamParser();
    const stream = concat(encodePacket(makeData(1)), encodePacket(makeData(2)));
    const received: TelemetryData[] = [];
    stream.forEach((byte) => received.push(...parser.push(Uint8Array.of(byte))));
    expect(seqs(received)).toEqual([1, 2]);
  });

  it('reassembles chunks that do not align with packet boundaries', () => {
    const parser = new PacketStreamParser();
    const stream = concat(encodePacket(makeData(1)), encodePacket(makeData(2)), encodePacket(makeData(3)));
    const received = [
      ...parser.push(stream.subarray(0, 10)),
      ...parser.push(stream.subarray(10, 45)),
      ...parser.push(stream.subarray(45)),
    ];
    expect(seqs(received)).toEqual([1, 2, 3]);
  });

  it('skips leading garbage bytes and synchronizes', () => {
    const parser = new PacketStreamParser();
    const garbage = Uint8Array.from([0x00, 0x13, 0xaa, 0x00, 0x55]);
    const packets = parser.push(concat(garbage, encodePacket(makeData(7))));
    expect(seqs(packets)).toEqual([7]);
    expect(parser.getStats().discardedBytes).toBe(garbage.length);
  });

  it('drops a corrupt packet and continues with the next one', () => {
    const parser = new PacketStreamParser();
    const broken = encodePacket(makeData(1));
    broken[15] ^= 0xff;
    const packets = parser.push(concat(broken, encodePacket(makeData(2))));
    expect(seqs(packets)).toEqual([2]);
    expect(parser.getStats().crcErrors).toBeGreaterThanOrEqual(1);
  });

  it('does not mis-sync when 0xAA 0x55 appears inside the payload', () => {
    const parser = new PacketStreamParser();
    const tricky: TelemetryData = { ...makeData(1), leftCount: 0x55aa55aa };
    const packets = parser.push(concat(encodePacket(tricky), encodePacket(makeData(2))));
    expect(seqs(packets)).toEqual([1, 2]);
    expect(packets[0].leftCount).toBe(0x55aa55aa);
  });

  it('counts lost packets from sequence-number gaps', () => {
    const parser = new PacketStreamParser();
    parser.push(concat(encodePacket(makeData(1)), encodePacket(makeData(2)), encodePacket(makeData(6))));
    expect(parser.getStats().lostPackets).toBe(3);
  });

  it('does not count losses when the device restarts (sequence decreases)', () => {
    const parser = new PacketStreamParser();
    parser.push(concat(encodePacket(makeData(500)), encodePacket(makeData(0)), encodePacket(makeData(1))));
    expect(parser.getStats().lostPackets).toBe(0);
  });

  it('resync drops partial data and the sequence reference but keeps the stats', () => {
    const parser = new PacketStreamParser();
    parser.push(concat(encodePacket(makeData(10)), encodePacket(makeData(11)).subarray(0, 12)));
    parser.resync();
    // After a reconnect the device sends seq 500: not counted as 488 lost packets.
    expect(seqs(parser.push(encodePacket(makeData(500))))).toEqual([500]);
    expect(parser.getStats()).toMatchObject({ validPackets: 2, lostPackets: 0 });
  });

  it('reset clears the buffer and statistics', () => {
    const parser = new PacketStreamParser();
    parser.push(encodePacket(makeData(1)).subarray(0, 20));
    parser.reset();
    expect(parser.push(encodePacket(makeData(2)))).toHaveLength(1);
    expect(parser.getStats().validPackets).toBe(1);
  });

  it('takes a chunk with more packets than one call returns', () => {
    const parser = new PacketStreamParser();
    const all = Array.from({ length: 150 }, (_, i) => i);
    expect(seqs(parser.push(concat(...all.map((i) => encodePacket(makeData(i))))))).toEqual(all);
    expect(parser.getStats()).toEqual({ validPackets: 150, crcErrors: 0, discardedBytes: 0, lostPackets: 0 });
  });

  it('enters each packet into the link statistics and the encoder history', () => {
    const parser = new PacketStreamParser();
    [1, 2, 4].forEach((seq) => parser.push(encodePacket(makeData(seq)), 5000 + seq * 20));
    expect(parser.link.snapshot(5080)).toMatchObject({ received: 3, lost: 1, restarts: 0, deviceDtMeanMs: 20 });
    expect(parser.history.latestTime).toBe(5080);
    expect(parser.history.valueAt(5060, 'left')).toBeCloseTo(1.5, 9);
    parser.reset(); // a new connection keeps the history, which finds restarts itself
    expect(parser.history.latestTime).toBe(5080);
  });
});
