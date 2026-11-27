/**
 * @file LiveMetrics.test.ts
 * @brief Canli olcum ozeti (aralik, ROM, Hz, kayip) testleri.
 */

import { TelemetryData } from '../../protocol/packet';
import {
  extendRange,
  LiveMetricsTracker,
  lossPercent,
  rangeOfMotion,
} from '../LiveMetrics';

function packet(seq: number, left: number, right: number): TelemetryData {
  return {
    sequenceNumber: seq,
    timestampMs: seq * 20,
    leftCount: 0,
    rightCount: 0,
    leftAngle: left,
    rightAngle: right,
  };
}

const NO_STATS = { validPackets: 0, crcErrors: 0, discardedBytes: 0, lostPackets: 0 };

describe('extendRange / rangeOfMotion', () => {
  it('ilk degerle aralik baslar, sonra genisler', () => {
    let range = extendRange(null, 10);
    expect(range).toEqual({ min: 10, max: 10 });
    range = extendRange(range, 95);
    range = extendRange(range, -3);
    expect(range).toEqual({ min: -3, max: 95 });
    expect(rangeOfMotion(range)).toBe(98);
  });

  it('gecersiz degeri yok sayar, bos aralikta ROM NaN olur', () => {
    expect(extendRange(null, Number.NaN)).toBeNull();
    expect(rangeOfMotion(null)).toBeNaN();
  });
});

describe('lossPercent', () => {
  it('kayip / (alinan + kayip) yuzdesini verir', () => {
    expect(lossPercent({ validPackets: 0, lostPackets: 0 })).toBe(0);
    expect(lossPercent({ validPackets: 95, lostPackets: 5 })).toBeCloseTo(5);
  });
});

describe('LiveMetricsTracker', () => {
  it('veri yokken acilar NaN, aralik bos ve hiz 0 olur', () => {
    const snap = new LiveMetricsTracker().snapshot(0, NO_STATS);
    expect(snap.leftAngle).toBeNaN();
    expect(snap.leftRange).toBeNull();
    expect(snap.packetRateHz).toBe(0);
  });

  it('son acilari ve iki bacagin araligini ayri tutar', () => {
    const tracker = new LiveMetricsTracker();
    tracker.addPacket(packet(0, 5, 3), 0);
    tracker.addPacket(packet(1, 90, 80), 20);
    tracker.addPacket(packet(2, 40, 35), 40);
    const snap = tracker.snapshot(40, NO_STATS);
    expect(snap.leftAngle).toBe(40);
    expect(snap.rightAngle).toBe(35);
    expect(snap.leftRange).toEqual({ min: 5, max: 90 });
    expect(snap.rightRange).toEqual({ min: 3, max: 80 });
  });

  it('son 1 saniyedeki paketlerden hizi hesaplar', () => {
    const tracker = new LiveMetricsTracker(1000);
    for (let i = 0; i < 100; i += 1) {
      tracker.addPacket(packet(i, 0, 0), i * 20); // 50 Hz, 0..1980 ms
    }
    expect(tracker.snapshot(1980, NO_STATS).packetRateHz).toBe(50);
    // Akis durunca hiz pencere boyunca duser ve 0 olur.
    expect(tracker.snapshot(2480, NO_STATS).packetRateHz).toBe(25);
    expect(tracker.snapshot(3000, NO_STATS).packetRateHz).toBe(0);
  });

  it('resetRange yalnizca araligi, reset her seyi sifirlar', () => {
    const tracker = new LiveMetricsTracker();
    tracker.addPacket(packet(0, 10, 20), 0);
    tracker.resetRange();
    let snap = tracker.snapshot(0, NO_STATS);
    expect(snap.leftRange).toBeNull();
    expect(snap.leftAngle).toBe(10);
    expect(snap.packetRateHz).toBe(1);

    tracker.reset();
    snap = tracker.snapshot(0, NO_STATS);
    expect(snap.leftAngle).toBeNaN();
    expect(snap.packetRateHz).toBe(0);
  });

  it('kayip yuzdesini ve alinan paket sayisini ayristirici istatistiginden alir', () => {
    const snap = new LiveMetricsTracker().snapshot(0, { ...NO_STATS, validPackets: 98, lostPackets: 2 });
    expect(snap.lossPercent).toBeCloseTo(2);
    expect(snap.receivedPackets).toBe(98);
  });
});
