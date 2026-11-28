/**
 * @file LiveMetrics.ts
 * @brief Pure logic for the live measurement summary (independent of React).
 *
 * From incoming packets it keeps the latest angles, the smallest / largest
 * angles seen during the session (range of motion, ROM), the data rate over
 * the last second (Hz) and the packet loss percentage.
 */

import { RATE_WINDOW_MS } from '../config/ui';
import { TelemetryData } from '../protocol/packet';
import { StreamStats } from '../protocol/PacketStreamParser';

export interface AngleRange {
  min: number;
  max: number;
}

export interface LiveMetrics {
  /** Angles from the latest packet; NaN before any data. */
  leftAngle: number;
  rightAngle: number;
  /** Range seen during the session; null before any data. */
  leftRange: AngleRange | null;
  rightRange: AngleRange | null;
  /** Rate computed from packets received in the last RATE_WINDOW_MS. */
  packetRateHz: number;
  /** Lost packets as a percentage of all expected packets. */
  lossPercent: number;
  /** Valid packets received since connecting. */
  receivedPackets: number;
}

export const EMPTY_METRICS: LiveMetrics = {
  leftAngle: Number.NaN,
  rightAngle: Number.NaN,
  leftRange: null,
  rightRange: null,
  packetRateHz: 0,
  lossPercent: 0,
  receivedPackets: 0,
};

/** Extends the range with a new value; ignores invalid values. */
export function extendRange(range: AngleRange | null, value: number): AngleRange | null {
  if (!Number.isFinite(value)) {
    return range;
  }
  if (range === null) {
    return { min: value, max: value };
  }
  return { min: Math.min(range.min, value), max: Math.max(range.max, value) };
}

/** Width of the range (ROM); NaN if there is no range. */
export function rangeOfMotion(range: AngleRange | null): number {
  return range === null ? Number.NaN : range.max - range.min;
}

/** Loss percentage = lost / (received + lost) * 100. */
export function lossPercent(stats: Pick<StreamStats, 'validPackets' | 'lostPackets'>): number {
  const expected = stats.validPackets + stats.lostPackets;
  return expected === 0 ? 0 : (stats.lostPackets / expected) * 100;
}

export class LiveMetricsTracker {
  private leftAngle = Number.NaN;

  private rightAngle = Number.NaN;

  private leftRange: AngleRange | null = null;

  private rightRange: AngleRange | null = null;

  /** Packet arrival times (ms), for the sliding window. */
  private arrivals: number[] = [];

  constructor(private readonly rateWindowMs: number = RATE_WINDOW_MS) {}

  addPacket(packet: TelemetryData, nowMs: number): void {
    this.leftAngle = packet.leftAngle;
    this.rightAngle = packet.rightAngle;
    this.leftRange = extendRange(this.leftRange, packet.leftAngle);
    this.rightRange = extendRange(this.rightRange, packet.rightAngle);
    this.arrivals.push(nowMs);
    this.pruneArrivals(nowMs);
  }

  snapshot(nowMs: number, stats: StreamStats): LiveMetrics {
    this.pruneArrivals(nowMs);
    return {
      leftAngle: this.leftAngle,
      rightAngle: this.rightAngle,
      leftRange: this.leftRange,
      rightRange: this.rightRange,
      packetRateHz: (this.arrivals.length * 1000) / this.rateWindowMs,
      lossPercent: lossPercent(stats),
      receivedPackets: stats.validPackets,
    };
  }

  /** Resets only the min/max range (for a new set of repetitions). */
  resetRange(): void {
    this.leftRange = null;
    this.rightRange = null;
  }

  /** Resets everything (for a new connection). */
  reset(): void {
    this.leftAngle = Number.NaN;
    this.rightAngle = Number.NaN;
    this.resetRange();
    this.arrivals = [];
  }

  private pruneArrivals(nowMs: number): void {
    const cutoff = nowMs - this.rateWindowMs;
    let drop = 0;
    while (drop < this.arrivals.length && this.arrivals[drop] <= cutoff) {
      drop += 1;
    }
    if (drop > 0) {
      this.arrivals.splice(0, drop);
    }
  }
}
