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
import { EMPTY_LINK, LinkSnapshot } from './LinkStats';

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
  /** Raw encoder counts from the latest packet; NaN before any data. */
  leftCount: number;
  rightCount: number;
  /** Count change per packet (dN per sample, Module 2's velocity indicator). */
  leftDeltaCount: number;
  rightDeltaCount: number;
  /** Angular velocity from consecutive packets (deg/s, device clock). */
  leftVelocity: number;
  rightVelocity: number;
  /** Packets dropped for a CRC error / bytes skipped while resynchronising. */
  crcErrors: number;
  discardedBytes: number;
  /** Rate, loss, restarts and device timestamp spacing (Module 2's link health). */
  link: LinkSnapshot;
  /** The board should send, but nothing arrives. */
  silent: boolean;
}

export const EMPTY_METRICS: LiveMetrics = {
  leftAngle: Number.NaN,
  rightAngle: Number.NaN,
  leftRange: null,
  rightRange: null,
  packetRateHz: 0,
  lossPercent: 0,
  receivedPackets: 0,
  leftCount: Number.NaN,
  rightCount: Number.NaN,
  leftDeltaCount: Number.NaN,
  rightDeltaCount: Number.NaN,
  leftVelocity: Number.NaN,
  rightVelocity: Number.NaN,
  crcErrors: 0,
  discardedBytes: 0,
  link: EMPTY_LINK,
  silent: false,
};

/** The snapshot without the values of the last packet: nobody knows how the knees are now. */
export const withoutAngles = (metrics: LiveMetrics): LiveMetrics => ({
  ...metrics,
  leftAngle: Number.NaN,
  rightAngle: Number.NaN,
  leftCount: Number.NaN,
  rightCount: Number.NaN,
  leftDeltaCount: Number.NaN,
  rightDeltaCount: Number.NaN,
  leftVelocity: Number.NaN,
  rightVelocity: Number.NaN,
});

/** So long an angle counts as the one of now (ms): the same rule as in the desktop program. */
export const patienceMs = (rateHz: number): number => Math.max(500, 2500 / Math.max(rateHz, 1));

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

  private last: TelemetryData | null = null;

  /** Last packet, or the start of the stream before it. */
  private heardAt = Number.NEGATIVE_INFINITY;

  private deltas = { left: Number.NaN, right: Number.NaN, leftVel: Number.NaN, rightVel: Number.NaN };

  constructor(private readonly rateWindowMs: number = RATE_WINDOW_MS) {}

  /** The board was told to send: from now on packets are expected. */
  expectPackets(nowMs: number): void {
    this.heardAt = nowMs;
  }

  isSilent(nowMs: number, rateHz: number): boolean {
    return nowMs - this.heardAt >= patienceMs(rateHz);
  }

  addPacket(packet: TelemetryData, nowMs: number): void {
    this.heardAt = nowMs;
    const prev = this.last;
    if (prev !== null && packet.sequenceNumber === prev.sequenceNumber + 1) {
      const dt = (packet.timestampMs - prev.timestampMs) / 1000;
      this.deltas = {
        left: packet.leftCount - prev.leftCount,
        right: packet.rightCount - prev.rightCount,
        leftVel: dt > 0 ? (packet.leftAngle - prev.leftAngle) / dt : Number.NaN,
        rightVel: dt > 0 ? (packet.rightAngle - prev.rightAngle) / dt : Number.NaN,
      };
    } else {
      this.deltas = { left: Number.NaN, right: Number.NaN, leftVel: Number.NaN, rightVel: Number.NaN };
    }
    this.last = packet;
    this.leftAngle = packet.leftAngle;
    this.rightAngle = packet.rightAngle;
    this.leftRange = extendRange(this.leftRange, packet.leftAngle);
    this.rightRange = extendRange(this.rightRange, packet.rightAngle);
    this.arrivals.push(nowMs);
    this.pruneArrivals(nowMs);
  }

  /** `stats` and `link` come from the parser, which sees every packet first. */
  snapshot(nowMs: number, stats: StreamStats, link: LinkSnapshot = EMPTY_LINK): LiveMetrics {
    this.pruneArrivals(nowMs);
    return {
      leftAngle: this.leftAngle,
      rightAngle: this.rightAngle,
      leftRange: this.leftRange,
      rightRange: this.rightRange,
      packetRateHz: (this.arrivals.length * 1000) / this.rateWindowMs,
      lossPercent: lossPercent(stats),
      receivedPackets: stats.validPackets,
      leftCount: this.last === null ? Number.NaN : this.last.leftCount,
      rightCount: this.last === null ? Number.NaN : this.last.rightCount,
      leftDeltaCount: this.deltas.left,
      rightDeltaCount: this.deltas.right,
      leftVelocity: this.deltas.leftVel,
      rightVelocity: this.deltas.rightVel,
      crcErrors: stats.crcErrors,
      discardedBytes: stats.discardedBytes,
      link,
      silent: false,
    };
  }

  /** Velocity of the latest packet pair (for the live series). */
  latestDeltas(): { left: number; right: number; leftVel: number; rightVel: number } {
    return this.deltas;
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
    this.last = null;
    this.deltas = { left: Number.NaN, right: Number.NaN, leftVel: Number.NaN, rightVel: Number.NaN };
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
