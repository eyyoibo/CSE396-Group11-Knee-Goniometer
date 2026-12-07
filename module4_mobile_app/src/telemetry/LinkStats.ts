/**
 * @file LinkStats.ts
 * @brief Telemetry stream health, as in the desktop app's link panel.
 *
 * Port of module2_interface_rmse/src/link_stats.py. Tracks the actual packet
 * rate, lost packets (sequence gaps), device restarts (the sequence number
 * jumping back) and the spacing of the ESP32 timestamps, which should equal
 * the stream period (20 ms at 50 Hz) with little jitter.
 */

const SEQ_MOD = 2 ** 32;
const HALF = SEQ_MOD / 2;

export interface LinkSnapshot {
  /** Packets per second over the rate window. */
  rateHz: number;
  received: number;
  lost: number;
  lossPercent: number;
  restarts: number;
  /** Mean / max spacing of consecutive device timestamps (ms); NaN before data. */
  deviceDtMeanMs: number;
  deviceDtMaxMs: number;
  /** Seconds since the last packet; NaN before the first one. */
  ageS: number;
}

export const EMPTY_LINK: LinkSnapshot = {
  rateHz: 0,
  received: 0,
  lost: 0,
  lossPercent: 0,
  restarts: 0,
  deviceDtMeanMs: Number.NaN,
  deviceDtMaxMs: Number.NaN,
  ageS: Number.NaN,
};

export class LinkStats {
  private arrivals: number[] = [];

  private deviceDt: number[] = [];

  private received = 0;

  private lost = 0;

  private restarts = 0;

  private lastSeq: number | null = null;

  private lastDeviceMs: number | null = null;

  private lastHostMs: number | null = null;

  constructor(
    private readonly rateWindowMs = 2000,
    private readonly dtWindow = 100,
  ) {}

  reset(): void {
    this.arrivals = [];
    this.deviceDt = [];
    this.received = 0;
    this.lost = 0;
    this.restarts = 0;
    this.lastSeq = null;
    this.lastDeviceMs = null;
    this.lastHostMs = null;
  }

  /** Registers one valid packet (sequence number, ESP32 ms, phone arrival ms). */
  update(seq: number, deviceMs: number, hostMs: number): void {
    if (this.lastSeq !== null) {
      const gap = (((seq - this.lastSeq) % SEQ_MOD) + SEQ_MOD) % SEQ_MOD;
      if (gap === 0 || gap > HALF) {
        this.restarts += 1;
        this.deviceDt = [];
      } else if (gap > 1) {
        this.lost += gap - 1;
      }
      if (gap === 1 && this.lastDeviceMs !== null) {
        const dt = (((deviceMs - this.lastDeviceMs) % SEQ_MOD) + SEQ_MOD) % SEQ_MOD;
        if (dt < 10_000) {
          this.deviceDt.push(dt);
          if (this.deviceDt.length > this.dtWindow) {
            this.deviceDt.shift();
          }
        }
      }
    }
    this.lastSeq = seq;
    this.lastDeviceMs = deviceMs;
    this.lastHostMs = hostMs;
    this.received += 1;
    this.arrivals.push(hostMs);
    this.trim(hostMs);
  }

  private trim(nowMs: number): void {
    let drop = 0;
    while (drop < this.arrivals.length && nowMs - this.arrivals[drop] > this.rateWindowMs) {
      drop += 1;
    }
    if (drop > 0) {
      this.arrivals = this.arrivals.slice(drop);
    }
  }

  snapshot(nowMs: number): LinkSnapshot {
    this.trim(nowMs);
    const n = this.arrivals.length;
    const span = n >= 2 ? this.arrivals[n - 1] - this.arrivals[0] : 0;
    const total = this.received + this.lost;
    const dts = this.deviceDt;
    return {
      rateHz: span > 0 ? ((n - 1) * 1000) / span : 0,
      received: this.received,
      lost: this.lost,
      lossPercent: total === 0 ? 0 : (100 * this.lost) / total,
      restarts: this.restarts,
      deviceDtMeanMs: dts.length === 0 ? Number.NaN : dts.reduce((a, b) => a + b, 0) / dts.length,
      deviceDtMaxMs: dts.length === 0 ? Number.NaN : Math.max(...dts),
      ageS: this.lastHostMs === null ? Number.NaN : (nowMs - this.lastHostMs) / 1000,
    };
  }
}
