/**
 * @file motionPipeline.ts
 * @brief The camera chain outside React: measured leg, filters, encoder
 *        history, pairing and the statistics the screens read.
 *
 *   PoseFrame -> measured leg (auto / left / right) -> knee + ankle angle
 *   -> median + low-pass for display -> paired with the encoder angle of the
 *   same leg at (capture time - latency) -> 5 s window and session stats.
 *
 * One instance lives for the app's lifetime (MotionProvider); frames are
 * processed as they arrive and React only sees periodic snapshots.
 */

import { CameraPairer, EncoderHistory, LiveComparison, PairedSample, SessionStats, WindowStats } from '../comparison/LiveComparison';
import { DisplaySmoother, Smoothing } from '../pose/filters';
import { measureLeg, SideSelector } from '../pose/kneeAngles';
import { PoseFrame, Side } from '../pose/landmarks';
import { CameraColumns } from '../recording/SessionRecorder';
import { CameraAgreement } from '../recording/types';
import { CameraSettings } from '../settings/settings';
import { SeriesStore } from '../telemetry/SeriesStore';

/** One processed camera frame. */
export interface CameraSample {
  /** Capture time on the phone clock (ms). */
  t: number;
  /** When the app received it (ms). */
  receivedAt: number;
  side: Side;
  kneeRaw: number;
  kneeSmooth: number;
  ankle: number;
  visibility: number;
  valid: boolean;
}

export const EMPTY_WINDOW: WindowStats = { n: 0, mae: Number.NaN, rmse: Number.NaN, bias: Number.NaN, validFraction: 0 };

export const EMPTY_SESSION: SessionStats = {
  n: 0,
  bias: Number.NaN,
  sd: Number.NaN,
  upperLoa: Number.NaN,
  lowerLoa: Number.NaN,
  peakFlexion: Number.NaN,
  discrepancy: Number.NaN,
  absDiscrepancy: Number.NaN,
  mae: Number.NaN,
  rmse: Number.NaN,
};

/** Frames used for the measured frame rate. */
const FPS_FRAMES = 30;

export class MotionPipeline {
  readonly history = new EncoderHistory();

  readonly comparison = new LiveComparison();

  private readonly selector = new SideSelector();

  private readonly pairer = new CameraPairer(this.history, this.comparison);

  private level: Smoothing = 'medium';

  private knee = new DisplaySmoother('medium', 30);

  private ankle = new DisplaySmoother('light', 30);

  private designedHz = 30;

  private lastSide: Side | null = null;

  private frameTimes: number[] = [];

  /** Latest processed camera sample. */
  latest: CameraSample | null = null;

  /** Latest frame and when it arrived, for the figures. */
  lastFrame: { frame: PoseFrame; receivedAt: number } | null = null;

  /** Latest valid encoder-camera pair (latency compensated). */
  lastPair: PairedSample | null = null;

  /** When the camera last reported that it sees nobody. */
  lastNoPose = 0;

  /** Pose estimation time of the latest camera frame (ms), as the camera page reports it. */
  inferenceMs = Number.NaN;

  constructor(private readonly series: SeriesStore) {}

  /** Measured camera frame rate (frames per second). */
  fps(): number {
    const ts = this.frameTimes;
    if (ts.length < 2) {
      return 0;
    }
    return ((ts.length - 1) * 1000) / Math.max(1, ts[ts.length - 1] - ts[0]);
  }

  /** Rebuilds the display filters for a smoothing level and a frame rate. */
  setSmoothing(level: Smoothing, hz = this.designedHz): void {
    const rate = Math.max(8, Math.min(60, hz));
    this.level = level;
    this.knee = new DisplaySmoother(level, rate);
    this.ankle = new DisplaySmoother(level === 'off' ? 'off' : 'light', rate);
    this.designedHz = rate;
  }

  /** Forgets the measured leg (the leg mode changed). */
  resetSide(): void {
    this.selector.reset();
    this.lastSide = null;
  }

  /** Starts over for a new camera source. */
  resetSource(now: number): void {
    this.resetSide();
    this.latest = null;
    this.lastFrame = null;
    this.lastPair = null;
    this.frameTimes = [];
    this.pairer.reset();
    this.knee.reset();
    this.ankle.reset();
    this.series.breakLine('cameraAngle', now);
    this.series.breakLine('difference', now);
  }

  /** Clears the agreement statistics. */
  resetComparison(): void {
    this.lastPair = null;
    this.comparison.reset();
    this.pairer.reset();
    this.series.clear('difference');
  }

  /** Stores one encoder packet (phone arrival time, ESP32 time, angles). */
  addEncoder(hostMs: number, deviceMs: number, left: number, right: number): void {
    this.history.add(hostMs, deviceMs, left, right);
  }

  setInferenceMs(ms: number): void {
    this.inferenceMs = ms;
  }

  /** Measures one camera frame and queues it for pairing. */
  processFrame(frame: PoseFrame, cfg: CameraSettings, now: number): CameraSample {
    this.frameTimes.push(frame.timestampMs);
    while (this.frameTimes.length > FPS_FRAMES) {
      this.frameTimes.shift();
    }
    const rate = this.fps();
    if (this.frameTimes.length >= FPS_FRAMES && Math.abs(rate - this.designedHz) / this.designedHz > 0.25) {
      this.setSmoothing(this.level, rate);
    }
    const side: Side = cfg.legMode === 'auto' ? this.selector.update(frame) : cfg.legMode;
    if (side !== this.lastSide) {
      // Never mix the two knees in one filter or one plotted line.
      this.knee.reset();
      this.ankle.reset();
      this.series.breakLine('cameraAngle', frame.timestampMs);
      this.series.breakLine('cameraAnkle', frame.timestampMs);
      this.series.breakLine('difference', frame.timestampMs);
      this.lastSide = side;
    }
    const leg = measureLeg(frame, side);
    const kneeSmooth = this.knee.update(leg.knee);
    const ankle = this.ankle.update(leg.ankle);
    const sample: CameraSample = {
      t: frame.timestampMs,
      receivedAt: now,
      side,
      kneeRaw: leg.knee,
      kneeSmooth,
      ankle,
      visibility: leg.visibility,
      valid: leg.valid,
    };
    this.latest = sample;
    this.lastFrame = { frame, receivedAt: now };
    this.series.push('cameraAngle', frame.timestampMs, kneeSmooth);
    this.series.push('cameraAnkle', frame.timestampMs, ankle);
    this.pairer.push(frame.timestampMs - cfg.latencyMs, side, cfg.metricsOn === 'raw' ? leg.knee : kneeSmooth);
    return sample;
  }

  /** The camera sees nobody: the latest sample becomes invalid. */
  noPose(t: number, now: number): void {
    this.lastNoPose = now;
    if (this.latest !== null) {
      this.latest = { ...this.latest, valid: false, kneeRaw: Number.NaN, kneeSmooth: Number.NaN };
    }
    this.series.breakLine('cameraAngle', t);
  }

  /** Pairs every queued camera sample the encoder history now covers. */
  pair(now: number): PairedSample[] {
    const paired = this.pairer.process(now);
    paired.forEach((p) => {
      this.series.push('difference', p.t, p.diff);
      if (Number.isFinite(p.diff)) {
        this.lastPair = p;
      }
    });
    return paired;
  }

  /**
   * Camera columns of a recorded row: the latest sample if it is recent
   * (at most 1.5 frame intervals, at least 50 ms, old), otherwise null.
   */
  columns(nowMs: number): CameraColumns | null {
    const s = this.latest;
    const rate = this.fps();
    const interval = rate > 0 ? 1000 / rate : 33;
    if (s === null || nowMs - s.receivedAt > Math.max(50, 1.5 * interval)) {
      return null;
    }
    return {
      cameraSide: s.side,
      cameraAngle: s.kneeRaw,
      cameraAnkle: s.ankle,
      visibility: s.visibility,
      validFlag: s.valid ? 1 : 0,
    };
  }

  /** Session agreement for the saved summary, or null without pairs. */
  agreement(): CameraAgreement | null {
    const st = this.comparison.sessionStats();
    return st.n === 0 ? null : {
      n: st.n,
      mae: st.mae,
      rmse: st.rmse,
      bias: st.bias,
      sd: st.sd,
      upperLoa: st.upperLoa,
      lowerLoa: st.lowerLoa,
      peakFlexion: st.peakFlexion,
      peakDiscrepancy: st.discrepancy,
    };
  }
}
