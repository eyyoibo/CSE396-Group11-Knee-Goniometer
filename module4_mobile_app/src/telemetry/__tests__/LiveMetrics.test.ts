/**
 * @file LiveMetrics.test.ts
 * @brief Tests for the live measurement summary (range, ROM, Hz, loss).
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
  it('starts the range with the first value, then widens it', () => {
    let range = extendRange(null, 10);
    expect(range).toEqual({ min: 10, max: 10 });
    range = extendRange(range, 95);
    range = extendRange(range, -3);
    expect(range).toEqual({ min: -3, max: 95 });
    expect(rangeOfMotion(range)).toBe(98);
  });

  it('ignores invalid values; ROM is NaN for an empty range', () => {
    expect(extendRange(null, Number.NaN)).toBeNull();
    expect(rangeOfMotion(null)).toBeNaN();
  });
});

describe('lossPercent', () => {
  it('returns lost / (received + lost) as a percentage', () => {
    expect(lossPercent({ validPackets: 0, lostPackets: 0 })).toBe(0);
    expect(lossPercent({ validPackets: 95, lostPackets: 5 })).toBeCloseTo(5);
  });
});

describe('LiveMetricsTracker', () => {
  it('without data the angles are NaN, the range is empty and the rate is 0', () => {
    const snap = new LiveMetricsTracker().snapshot(0, NO_STATS);
    expect(snap.leftAngle).toBeNaN();
    expect(snap.leftRange).toBeNull();
    expect(snap.packetRateHz).toBe(0);
  });

  it('keeps the latest angles and a separate range for each leg', () => {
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

  it('computes the rate from packets in the last second', () => {
    const tracker = new LiveMetricsTracker(1000);
    for (let i = 0; i < 100; i += 1) {
      tracker.addPacket(packet(i, 0, 0), i * 20); // 50 Hz, 0..1980 ms
    }
    expect(tracker.snapshot(1980, NO_STATS).packetRateHz).toBe(50);
    // When the stream stops, the rate falls across the window to 0.
    expect(tracker.snapshot(2480, NO_STATS).packetRateHz).toBe(25);
    expect(tracker.snapshot(3000, NO_STATS).packetRateHz).toBe(0);
  });

  it('resetRange clears only the range; reset clears everything', () => {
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

  it('takes the loss percentage and received count from the parser stats', () => {
    const snap = new LiveMetricsTracker().snapshot(0, { ...NO_STATS, validPackets: 98, lostPackets: 2 });
    expect(snap.lossPercent).toBeCloseTo(2);
    expect(snap.receivedPackets).toBe(98);
  });
});
