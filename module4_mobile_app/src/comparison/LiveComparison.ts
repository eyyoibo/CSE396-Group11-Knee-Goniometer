/**
 * @file LiveComparison.ts
 * @brief Pairs camera knee angles with the encoder angle of the same leg at
 *        the same moment (port of module2_interface_rmse/src/comparison.py).
 *
 * Timing:
 * - Encoder packets carry the ESP32 timestamp. Bluetooth adds a variable
 *   delay, so the phone arrival time is jittery. EncoderHistory maps device
 *   timestamps onto the phone clock with the smallest observed arrival delay
 *   (the packets that arrived fastest), which removes most of that jitter.
 * - Camera samples use the phone time at which the frame was captured;
 *   pose estimation time does not matter. `latencyMs` shifts them earlier to
 *   compensate for the camera's own exposure / processing delay.
 * - The encoder angle at the camera time is linearly interpolated between
 *   the two neighbouring packets. A camera frame usually arrives before the
 *   encoder packet of the same moment, so CameraPairer queues it until the
 *   encoder data covers it (or gives up after `maxWaitMs`).
 */

import { Side } from '../pose/landmarks';
import { BlandAltman, blandAltman, PairStats, pairStats, PeakDiscrepancy, peakDiscrepancy } from './agreement';

const SEQ_MOD = 2 ** 32;

export class EncoderHistory {
  private t: number[] = [];

  private left: number[] = [];

  private right: number[] = [];

  private offsets: number[] = [];

  private lastDeviceMs: number | null = null;

  private deviceBaseMs = 0;

  constructor(
    private readonly keepMs = 15_000,
    private readonly offsetWindow = 500,
    private readonly maxGapMs = 60,
  ) {}

  reset(): void {
    this.t = [];
    this.left = [];
    this.right = [];
    this.offsets = [];
    this.lastDeviceMs = null;
    this.deviceBaseMs = 0;
  }

  /** Stores one packet; returns its estimated measurement time on the phone clock (ms). */
  add(hostMs: number, deviceMs: number, leftDeg: number, rightDeg: number): number {
    if (this.lastDeviceMs !== null) {
      const step = (((deviceMs - this.lastDeviceMs) % SEQ_MOD) + SEQ_MOD) % SEQ_MOD;
      if (step > SEQ_MOD / 2) {
        this.reset(); // the timestamp went backwards: the ESP32 restarted
      } else if (deviceMs < this.lastDeviceMs) {
        this.deviceBaseMs += SEQ_MOD; // uint32 wrap
      }
    }
    this.lastDeviceMs = deviceMs;
    const device = this.deviceBaseMs + deviceMs;
    this.offsets.push(hostMs - device);
    if (this.offsets.length > this.offsetWindow) {
      this.offsets.shift();
    }
    let t = device + Math.min(...this.offsets);
    const last = this.t[this.t.length - 1];
    if (last !== undefined && t <= last) {
      t = last + 0.001;
    }
    this.t.push(t);
    this.left.push(leftDeg);
    this.right.push(rightDeg);
    let drop = 0;
    while (drop < this.t.length && t - this.t[drop] > this.keepMs) {
      drop += 1;
    }
    if (drop > 0) {
      this.t.splice(0, drop);
      this.left.splice(0, drop);
      this.right.splice(0, drop);
    }
    return t;
  }

  get latestTime(): number | null {
    return this.t.length === 0 ? null : this.t[this.t.length - 1];
  }

  /** Encoder angle of `side` at phone time `t`; NaN outside the data or across a gap. */
  valueAt(t: number, side: Side): number {
    const values = side === 'left' ? this.left : this.right;
    const times = this.t;
    let lo = 0;
    let hi = times.length;
    while (lo < hi) {
      const mid = (lo + hi) >> 1;
      if (times[mid] < t) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    const i = lo;
    if (i < times.length && Math.abs(times[i] - t) < 1e-6) {
      return values[i];
    }
    if (i === 0 || i >= times.length) {
      return Number.NaN;
    }
    const t0 = times[i - 1];
    const t1 = times[i];
    if (t1 - t0 > this.maxGapMs) {
      return Number.NaN;
    }
    const w = (t - t0) / (t1 - t0);
    return values[i - 1] + w * (values[i] - values[i - 1]);
  }
}

export interface PairedSample {
  t: number;
  side: Side;
  encoder: number;
  camera: number;
  /** camera - encoder, NaN if either is missing. */
  diff: number;
}

export interface WindowStats extends PairStats {
  /** Valid pairs / all camera samples in the window. */
  validFraction: number;
}

export interface SessionStats extends BlandAltman, PeakDiscrepancy {
  mae: number;
  rmse: number;
}

/** Sliding-window (5 s) and whole-session statistics of camera - encoder. */
export class LiveComparison {
  private recent: PairedSample[] = [];

  private sessionEncoder: number[] = [];

  private sessionCamera: number[] = [];

  constructor(private readonly windowMs = 5000, private readonly maxSessionPairs = 200_000) {}

  reset(): void {
    this.recent = [];
    this.sessionEncoder = [];
    this.sessionCamera = [];
  }

  add(t: number, side: Side, encoder: number, camera: number): PairedSample {
    const valid = Number.isFinite(encoder) && Number.isFinite(camera);
    const sample = { t, side, encoder, camera, diff: valid ? camera - encoder : Number.NaN };
    this.recent.push(sample);
    let drop = 0;
    while (drop < this.recent.length && t - this.recent[drop].t > this.windowMs) {
      drop += 1;
    }
    if (drop > 0) {
      this.recent.splice(0, drop);
    }
    if (valid && this.sessionEncoder.length < this.maxSessionPairs) {
      this.sessionEncoder.push(encoder);
      this.sessionCamera.push(camera);
    }
    return sample;
  }

  windowStats(): WindowStats {
    const enc = this.recent.map((r) => r.encoder);
    const cam = this.recent.map((r) => r.camera);
    const stats = pairStats(enc, cam);
    return { ...stats, validFraction: this.recent.length === 0 ? 0 : stats.n / this.recent.length };
  }

  sessionStats(): SessionStats {
    const enc = this.sessionEncoder;
    const cam = this.sessionCamera;
    const pairs = pairStats(enc, cam);
    return { ...blandAltman(enc, cam), ...peakDiscrepancy(enc, cam), mae: pairs.mae, rmse: pairs.rmse };
  }

  /**
   * All valid session pairs, for the Bland-Altman scatter. New arrays every
   * time: the plot is only drawn again when it gets other arrays.
   */
  sessionPairs(): { encoder: readonly number[]; camera: readonly number[] } {
    return { encoder: this.sessionEncoder.slice(), camera: this.sessionCamera.slice() };
  }
}

/** Holds camera samples until the encoder history covers their time, then pairs them. */
export class CameraPairer {
  private queue: { t: number; side: Side; camera: number }[] = [];

  constructor(
    private readonly history: EncoderHistory,
    private readonly comparison: LiveComparison,
    private readonly maxWaitMs = 500,
  ) {}

  reset(): void {
    this.queue = [];
  }

  push(t: number, side: Side, camera: number): void {
    this.queue.push({ t, side, camera });
  }

  /** Pairs every queued sample that can be paired at phone time `now`. */
  process(now: number): PairedSample[] {
    const out: PairedSample[] = [];
    const latest = this.history.latestTime;
    while (this.queue.length > 0) {
      const { t, side, camera } = this.queue[0];
      const covered = latest !== null && t <= latest;
      if (!covered && now - t < this.maxWaitMs) {
        break;
      }
      this.queue.shift();
      const encoder = covered ? this.history.valueAt(t, side) : Number.NaN;
      out.push(this.comparison.add(t, side, encoder, camera));
    }
    return out;
  }
}
