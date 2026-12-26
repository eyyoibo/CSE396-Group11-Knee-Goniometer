/**
 * @file MotionContext.tsx
 * @brief Camera pipeline, encoder-camera comparison and the pose the figures and
 *        the movements share.
 *
 *   camera page (MediaPipe) -> PoseFrame -> measured leg (auto / left / right)
 *   -> knee + ankle angle -> median + low-pass for display
 *   -> paired with the encoder angle of the same leg at the same moment
 *   -> MAE / RMSE / bias over 5 s, session Bland-Altman and peak discrepancy.
 *
 * Frames arrive at camera rate (15-30 fps). They are processed as they come,
 * outside React state; the screens get a snapshot four times a second and
 * the figures subscribe to `subscribeBody`, which ticks at 30 Hz only while a
 * figure is on screen. The pose itself is made by libkg (figure/BodyTracker.ts).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, {
  createContext,
  useCallback,
  useContext,
  useEffect,
  useMemo,
  useRef,
  useState,
} from 'react';

import { WindowStats } from '../comparison/LiveComparison';
import { BodyTracker, BodyUpdate, LOST_MS } from '../figure/BodyTracker';
import { gaussian, SIMULATED_CAMERA, simulatedFrame } from '../figure/simulatedCamera';
import { decodeFrame, Side } from '../pose/landmarks';
import { CameraAgreement } from '../recording/types';
import { CameraSettings } from '../settings/settings';
import { patienceMs } from '../telemetry/LiveMetrics';
import { Emitter, Unsubscribe } from '../utils/Emitter';
import { CameraSample, EMPTY_SESSION, EMPTY_WINDOW, MotionPipeline } from './motionPipeline';
import { useTelemetry } from './TelemetryContext';

export type { CameraSample } from './motionPipeline';

export type CameraSource = 'off' | 'phone' | 'simulated';

export type CameraState = 'idle' | 'loading' | 'ready' | 'error' | 'stopped';

export interface CameraStatus {
  state: CameraState;
  message: string;
}

export interface MotionSnapshot {
  latest: CameraSample | null;
  /** Encoder angle of the measured leg now, for the side-by-side read-out. */
  encoderNow: number;
  /**
   * Latest camera - encoder difference of a pair taken at the same moment
   * (latency compensated, on the metric angle), as the statistics use it.
   */
  pairedDiff: number;
  window: WindowStats;
  session: CameraAgreement;
  fps: number;
  inferenceMs: number;
  /** The camera runs but sees nobody (or not the legs). */
  noPerson: boolean;
  /** The camera should run, but sends no pictures. */
  stands: boolean;
}

export interface MotionContextValue {
  source: CameraSource;
  setSource: (source: CameraSource) => void;
  status: CameraStatus;
  snapshot: MotionSnapshot;
  /** The camera view forwards every page message here. */
  handleCameraMessage: (message: Record<string, unknown>) => void;
  /** Figures subscribe here; the feed runs only while someone listens. */
  subscribeBody: (listener: (update: BodyUpdate) => void) => Unsubscribe;
  /** Clears the session agreement statistics (also done when a recording starts). */
  resetComparison: () => void;
  /** Valid (encoder, camera) pairs of the session, for the Bland-Altman scatter. */
  sessionPairs: () => { encoder: Float64Array; camera: Float64Array };
  camera: CameraSettings;
  updateCamera: (patch: Partial<CameraSettings>) => void;
}

const EMPTY_SNAPSHOT: MotionSnapshot = {
  latest: null,
  encoderNow: Number.NaN,
  pairedDiff: Number.NaN,
  window: EMPTY_WINDOW,
  session: EMPTY_SESSION,
  fps: 0,
  inferenceMs: Number.NaN,
  noPerson: false,
  stands: false,
};

const FEED_MS = 33;
const SNAPSHOT_MS = 250;
const PROCESS_MS = 100;
/** Length of the comparison window: without a newer pair its numbers are old. */
const WINDOW_MS = 5000;

const MotionContext = createContext<MotionContextValue | null>(null);

export interface MotionProviderProps {
  children: React.ReactNode;
  /** Random source for the simulated camera (tests). */
  random?: () => number;
}

export const MotionProvider: React.FC<MotionProviderProps> = ({ children, random = Math.random }) => {
  const { client, series, registerCameraBridge, settings, updateSettings, deviceSettings } = useTelemetry();
  const { camera, sitting, fromFront } = settings;
  const sittingRef = useRef(sitting);
  const fromFrontRef = useRef(fromFront);
  /** Camera settings for the frame callbacks; updated in an effect and by updateCamera. */
  const cameraRef = useRef(camera);
  const sourceRef = useRef<CameraSource>('off');
  /** Last message of a running camera page; null while it does not run. */
  const heardAt = useRef<number | null>(null);
  const [pipeline] = useState(() => new MotionPipeline(series));
  const [feed] = useState(() => new Emitter<BodyUpdate>());
  const [tracker] = useState(() => new BodyTracker());
  const feedTimer = useRef<ReturnType<typeof setInterval> | null>(null);

  const [source, setSourceState] = useState<CameraSource>('off');
  const [status, setStatus] = useState<CameraStatus>({ state: 'idle', message: '' });
  const [snapshot, setSnapshot] = useState<MotionSnapshot>(EMPTY_SNAPSHOT);

  useEffect(() => {
    cameraRef.current = camera;
    sittingRef.current = sitting;
    fromFrontRef.current = fromFront;
  }, [camera, sitting, fromFront]);

  useEffect(() => {
    pipeline.setSmoothing(camera.smoothing);
  }, [camera.smoothing, pipeline]);

  useEffect(() => {
    pipeline.resetSide();
  }, [camera.legMode, pipeline]);

  const handleCameraMessage = useCallback((message: Record<string, unknown>) => {
    if (sourceRef.current !== 'phone') {
      return;
    }
    if (message.type === 'status') {
      heardAt.current = message.state === 'ready' ? Date.now() : null;
    } else if (heardAt.current !== null) {
      heardAt.current = Date.now();
    }
    switch (message.type) {
      case 'status': {
        const state = message.state as CameraState;
        if (['idle', 'loading', 'ready', 'error', 'stopped'].includes(state)) {
          setStatus({ state, message: typeof message.message === 'string' ? message.message : '' });
        }
        break;
      }
      case 'pose': {
        const frame = decodeFrame(message);
        if (frame !== null) {
          if (typeof message.ms === 'number') {
            pipeline.setInferenceMs(message.ms);
          }
          pipeline.processFrame(frame, cameraRef.current, Date.now());
          tracker.addFrame(frame, Date.now());
        }
        break;
      }
      case 'nopose':
        pipeline.noPose(typeof message.t === 'number' ? message.t : Date.now(), Date.now());
        tracker.addFrame(null, Date.now());
        break;
      default:
        break;
    }
  }, [pipeline, tracker]);

  /* The parser of the client enters every encoder packet into this history. */
  useEffect(() => {
    pipeline.useHistory(client.history);
  }, [client, pipeline]);

  const resetComparison = useCallback(() => pipeline.resetComparison(), [pipeline]);

  /* The recording reads the camera columns and the session agreement from here. */
  useEffect(() => registerCameraBridge({
    columns: (nowMs: number) => pipeline.columns(nowMs),
    agreement: () => pipeline.agreement(),
    source: () => (sourceRef.current === 'off' ? null : sourceRef.current),
    resetSession: () => pipeline.resetComparison(),
  }), [registerCameraBridge, pipeline]);

  /** Encoder angle now; NaN = no recent packet. */
  const encoderAt = useCallback((side: Side) => {
    const last = series.get(side === 'left' ? 'leftAngle' : 'rightAngle').last();
    return last !== null && Date.now() - last.t < patienceMs(deviceSettings.rateHz) ? last.v : Number.NaN;
  }, [deviceSettings.rateHz, series]);

  /* Pairing, the simulated camera and the screen snapshot. */
  useEffect(() => {
    const process = setInterval(() => pipeline.pair(Date.now()), PROCESS_MS);
    const simulate = setInterval(() => {
      if (sourceRef.current !== 'simulated') {
        return;
      }
      const t = Date.now();
      const delayed = (side: Side) => {
        const v = pipeline.history.valueAt(t - SIMULATED_CAMERA.delayMs, side);
        return Number.isFinite(v) ? v : encoderAt(side);
      };
      const [left, right] = [delayed('left'), delayed('right')];
      if (!Number.isFinite(left) && !Number.isFinite(right)) {
        // Without a board there is nothing to imitate.
        pipeline.noPose(t, t);
        tracker.addFrame(null, t);
        return;
      }
      const noisy = (v: number) => (Number.isFinite(v)
        ? v + SIMULATED_CAMERA.biasDeg + gaussian(random) * SIMULATED_CAMERA.noiseDeg
        : 0);
      const frame = simulatedFrame(noisy(left), noisy(right), t, sittingRef.current);
      pipeline.processFrame(frame, cameraRef.current, t);
      tracker.addFrame(frame, t);
    }, Math.round(1000 / SIMULATED_CAMERA.fps));
    const snap = setInterval(() => {
      const now = Date.now();
      const live = sourceRef.current !== 'off';
      const stands = sourceRef.current === 'phone' && heardAt.current !== null && now - heardAt.current > LOST_MS;
      const noPerson = live && !stands && pipeline.lastNoPose > (pipeline.latest?.receivedAt ?? 0);
      const pairAge = pipeline.lastPair === null ? Number.POSITIVE_INFINITY : now - pipeline.lastPair.t;
      // The leg stays known, its angles are only those of the last picture.
      const latest = pipeline.latest !== null && (stands || noPerson)
        ? { ...pipeline.latest, valid: false, kneeRaw: Number.NaN, kneeSmooth: Number.NaN, ankle: Number.NaN }
        : pipeline.latest;
      const side = latest?.side ?? 'left';
      setSnapshot({
        latest: live ? latest : null,
        encoderNow: encoderAt(side),
        pairedDiff: live && !stands && pipeline.lastPair !== null && pairAge < 2000 ? pipeline.lastPair.diff : Number.NaN,
        window: live && pairAge < WINDOW_MS ? pipeline.comparison.windowStats() : EMPTY_WINDOW,
        session: pipeline.comparison.sessionStats(),
        fps: live && !stands ? pipeline.fps() : 0,
        inferenceMs: sourceRef.current === 'phone' ? pipeline.inferenceMs : Number.NaN,
        noPerson,
        stands,
      });
    }, SNAPSHOT_MS);
    return () => {
      clearInterval(process);
      clearInterval(simulate);
      clearInterval(snap);
    };
  }, [encoderAt, pipeline, random, tracker]);

  /* Pose feed for the figures: only runs while one is subscribed. */
  const tick = useCallback(() => {
    feed.emit(tracker.update(Date.now(), {
      encoder: { left: encoderAt('left'), right: encoderAt('right') },
      camera: sourceRef.current,
      latest: pipeline.latest,
      kneesFromEncoder: cameraRef.current.kneesFromEncoder,
      sitting: sittingRef.current,
      fromFront: fromFrontRef.current,
    }));
  }, [encoderAt, feed, pipeline, tracker]);

  const subscribeBody = useCallback((listener: (update: BodyUpdate) => void) => {
    const off = feed.subscribe(listener);
    if (feedTimer.current === null) {
      feedTimer.current = setInterval(tick, FEED_MS);
    }
    tick();
    return () => {
      off();
      if (feed.size === 0 && feedTimer.current !== null) {
        clearInterval(feedTimer.current);
        feedTimer.current = null;
      }
    };
  }, [feed, tick]);

  useEffect(() => () => {
    if (feedTimer.current !== null) {
      clearInterval(feedTimer.current);
      feedTimer.current = null;
    }
  }, []);

  const setSource = useCallback((next: CameraSource) => {
    sourceRef.current = next;
    heardAt.current = null;
    setSourceState(next);
    pipeline.resetSource(Date.now());
    tracker.cameraChanged();
    setStatus(next === 'simulated'
      ? { state: 'ready', message: 'Simulated camera: the encoder angle + 2° bias, 1.5° noise, 40 ms delay' }
      : { state: next === 'phone' ? 'loading' : 'idle', message: '' });
  }, [pipeline, tracker]);

  const updateCamera = useCallback((patch: Partial<CameraSettings>) => {
    const next = { ...cameraRef.current, ...patch };
    cameraRef.current = next;
    updateSettings({ camera: next });
  }, [updateSettings]);

  const sessionPairs = useCallback(() => pipeline.comparison.sessionPairs(), [pipeline]);

  const value = useMemo<MotionContextValue>(() => ({
    source,
    setSource,
    status,
    snapshot,
    handleCameraMessage,
    subscribeBody,
    resetComparison,
    sessionPairs,
    camera,
    updateCamera,
  }), [source, setSource, status, snapshot, handleCameraMessage, subscribeBody, resetComparison, sessionPairs,
    camera, updateCamera]);

  return <MotionContext.Provider value={value}>{children}</MotionContext.Provider>;
};

export function useMotion(): MotionContextValue {
  const value = useContext(MotionContext);
  if (value === null) {
    throw new Error('useMotion must be used inside a MotionProvider.');
  }
  return value;
}
