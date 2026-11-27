/**
 * @file LiveMetrics.ts
 * @brief Canli olcum ozetini hesaplayan saf mantik (React'ten bagimsiz).
 *
 * Gelen paketlerden son acilari, seans boyunca gorulen en kucuk / en buyuk
 * acilari (hareket acikligi, ROM), son bir saniyedeki veri hizini (Hz) ve
 * paket kaybi yuzdesini tutar.
 */

import { RATE_WINDOW_MS } from '../config/ui';
import { TelemetryData } from '../protocol/packet';
import { StreamStats } from '../protocol/PacketStreamParser';

export interface AngleRange {
  min: number;
  max: number;
}

export interface LiveMetrics {
  /** Son paketteki acilar; henuz veri yoksa NaN. */
  leftAngle: number;
  rightAngle: number;
  /** Seans boyunca gorulen aralik; henuz veri yoksa null. */
  leftRange: AngleRange | null;
  rightRange: AngleRange | null;
  /** Son RATE_WINDOW_MS icinde gelen paketlerden hesaplanan hiz. */
  packetRateHz: number;
  /** Kayip paketlerin, beklenen tum paketlere orani (yuzde). */
  lossPercent: number;
  /** Baglantidan beri alinan gecerli paket sayisi. */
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

/** Araligi yeni degerle genisletir; gecersiz degerleri yok sayar. */
export function extendRange(range: AngleRange | null, value: number): AngleRange | null {
  if (!Number.isFinite(value)) {
    return range;
  }
  if (range === null) {
    return { min: value, max: value };
  }
  return { min: Math.min(range.min, value), max: Math.max(range.max, value) };
}

/** Araligin genisligi (ROM); aralik yoksa NaN. */
export function rangeOfMotion(range: AngleRange | null): number {
  return range === null ? Number.NaN : range.max - range.min;
}

/** Kayip yuzdesi = kayip / (alinan + kayip) * 100. */
export function lossPercent(stats: Pick<StreamStats, 'validPackets' | 'lostPackets'>): number {
  const expected = stats.validPackets + stats.lostPackets;
  return expected === 0 ? 0 : (stats.lostPackets / expected) * 100;
}

export class LiveMetricsTracker {
  private leftAngle = Number.NaN;

  private rightAngle = Number.NaN;

  private leftRange: AngleRange | null = null;

  private rightRange: AngleRange | null = null;

  /** Paketlerin geldigi anlar (ms); kayan pencere icin. */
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

  /** Yalnizca min/maks araligini sifirlar (yeni tekrar serisi icin). */
  resetRange(): void {
    this.leftRange = null;
    this.rightRange = null;
  }

  /** Her seyi sifirlar (yeni baglanti icin). */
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
