/**
 * @file LinkStats.ts
 * @brief Telemetry stream health, as in the desktop app's link panel.
 *
 * The calculation is libkg's (core/src/link_stats.c): the actual packet rate,
 * lost packets (sequence gaps), device restarts (the sequence number jumping
 * back) and the spacing of the ESP32 timestamps, which should equal the stream
 * period (20 ms at 50 Hz) with little jitter.
 */

import { Kind, libkg, newState } from '../../modules/knee-goniometer';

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
  /** Memory of the C object; PacketStreamParser passes it to libkg. */
  readonly state = newState(Kind.link);

  /** `dtWindow`: packets the timestamp spacing is measured over, at most 100. */
  constructor(private readonly rateWindowMs = 2000, private readonly dtWindow = 100) {
    this.reset();
  }

  reset(): void {
    libkg.linkInit(this.state, this.rateWindowMs, this.dtWindow);
  }

  /** Registers one valid packet (sequence number, ESP32 ms, phone arrival ms). */
  update(seq: number, deviceMs: number, hostMs: number): void {
    libkg.linkUpdate(this.state, seq, deviceMs, hostMs);
  }

  snapshot(nowMs: number): LinkSnapshot {
    const values = new Float64Array(8);
    libkg.linkSnapshot(this.state, nowMs, values);
    const [rateHz, received, lost, lossPercent, restarts, deviceDtMeanMs, deviceDtMaxMs, ageS] = values;
    return { rateHz, received, lost, lossPercent, restarts, deviceDtMeanMs, deviceDtMaxMs, ageS };
  }
}
