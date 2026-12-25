/**
 * @file LiveComparison.ts
 * @brief Pairs camera knee angles with the encoder angle of the same leg at
 *        the same moment (libkg, core/src/comparison.c).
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

import {
  Kind, libkg, newState, PAIR_VALUES, PAIRER_CAPACITY, SideIndex, sideName,
} from '../../modules/knee-goniometer';
import { Side } from '../pose/landmarks';
import { CameraAgreement } from '../recording/types';
import { agreement, AGREEMENT_VALUES, toAgreement } from './agreement';

export class EncoderHistory {
  /** Memory of the C object; PacketStreamParser and CameraPairer pass it to libkg. */
  readonly state = newState(Kind.history);

  /** `offsetWindow`: packets the smallest delay is taken from, at most 500. */
  constructor(
    private readonly keepMs = 15_000,
    private readonly offsetWindow = 500,
    private readonly maxGapMs = 60,
  ) {
    this.reset();
  }

  reset(): void {
    libkg.historyInit(this.state, this.keepMs, this.offsetWindow, this.maxGapMs);
  }

  /** Stores one packet; returns its estimated measurement time on the phone clock (ms). */
  add(hostMs: number, deviceMs: number, leftDeg: number, rightDeg: number): number {
    return libkg.historyAdd(this.state, hostMs, deviceMs, leftDeg, rightDeg);
  }

  get latestTime(): number | null {
    const t = libkg.historyLatest(this.state);
    return Number.isNaN(t) ? null : t;
  }

  /** Encoder angle of `side` at phone time `t`; NaN outside the data or across a gap. */
  valueAt(t: number, side: Side): number {
    return libkg.historyValueAt(this.state, t, SideIndex[side]);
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

export interface WindowStats {
  n: number;
  mae: number;
  rmse: number;
  bias: number;
  /** Valid pairs / all camera samples in the window. */
  validFraction: number;
}

/** Sliding-window (5 s) and whole-session statistics of camera - encoder. */
export class LiveComparison {
  /** Memory of the sliding window; CameraPairer passes it to libkg. */
  readonly window = newState(Kind.window);

  /** Valid pairs of the session; the arrays grow, `count` of them are in use. */
  private encoder = new Float64Array(1024);

  private camera = new Float64Array(1024);

  private count = 0;

  constructor(private readonly windowMs = 5000, private readonly maxSessionPairs = 200_000) {
    this.reset();
  }

  reset(): void {
    libkg.windowInit(this.window, this.windowMs);
    this.encoder = new Float64Array(1024);
    this.camera = new Float64Array(1024);
    this.count = 0;
  }

  add(t: number, side: Side, encoder: number, camera: number): PairedSample {
    libkg.windowAdd(this.window, t, encoder, camera);
    return this.addToSession(t, side, encoder, camera);
  }

  /** The session part of add(), for a pair that is already in the window. */
  addToSession(t: number, side: Side, encoder: number, camera: number): PairedSample {
    const diff = camera - encoder;
    const valid = Number.isFinite(diff);
    if (valid && this.count < this.maxSessionPairs) {
      if (this.count === this.encoder.length) {
        this.encoder = grown(this.encoder);
        this.camera = grown(this.camera);
      }
      this.encoder[this.count] = encoder;
      this.camera[this.count] = camera;
      this.count += 1;
    }
    return { t, side, encoder, camera, diff: valid ? diff : Number.NaN };
  }

  windowStats(): WindowStats {
    const out = new Float64Array(AGREEMENT_VALUES);
    const validFraction = libkg.windowStats(this.window, out);
    const { n, mae, rmse, bias } = toAgreement(out);
    return { n, mae, rmse, bias, validFraction };
  }

  sessionStats(): CameraAgreement {
    const { encoder, camera } = this.sessionPairs();
    return agreement(encoder, camera);
  }

  /**
   * All valid session pairs, for the Bland-Altman scatter. New views every
   * time: the plot is only drawn again when it gets other arrays.
   */
  sessionPairs(): { encoder: Float64Array; camera: Float64Array } {
    return { encoder: this.encoder.subarray(0, this.count), camera: this.camera.subarray(0, this.count) };
  }
}

function grown(values: Float64Array<ArrayBuffer>): Float64Array<ArrayBuffer> {
  const larger = new Float64Array(2 * values.length);
  larger.set(values);
  return larger;
}

/**
 * Holds camera samples until the encoder history covers their time, then
 * pairs them. At most 256 wait at a time.
 */
export class CameraPairer {
  /** Memory of the C object; LegTracker passes it to libkg. */
  readonly state = newState(Kind.pairer);

  private readonly out = new Float64Array(PAIRER_CAPACITY * PAIR_VALUES);

  constructor(
    /** The packets to pair with; another one after a change of the data source. */
    public history: EncoderHistory,
    private readonly comparison: LiveComparison,
    private readonly maxWaitMs = 500,
  ) {
    this.reset();
  }

  reset(): void {
    libkg.pairerInit(this.state, this.maxWaitMs);
  }

  push(t: number, side: Side, camera: number): void {
    libkg.pairerPush(this.state, t, SideIndex[side], camera);
  }

  /** Pairs every queued sample that can be paired at phone time `now`. */
  process(now: number): PairedSample[] {
    const { out } = this;
    const count = libkg.pair(this.state, this.history.state, this.comparison.window, now, out);
    return Array.from({ length: count }, (_, i) => {
      const [t, side, encoder, camera] = out.subarray(i * PAIR_VALUES);
      return this.comparison.addToSession(t, sideName(side), encoder, camera);
    });
  }
}
