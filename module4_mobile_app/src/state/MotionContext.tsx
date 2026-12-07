/**
 * @file MotionContext.tsx
 * @brief Camera pipeline, encoder-camera comparison and the pose feed of the
 *        2D / 3D simulations.
 *
 * Mirrors Module 2's camera chain on the phone:
 *   camera page (MediaPipe) -> PoseFrame -> measured leg (auto / left / right)
 *   -> knee + ankle angle -> median + low-pass for display
 *   -> paired with the encoder angle of the same leg at the same moment
 *   -> MAE / RMSE / bias over 5 s, session Bland-Altman and peak discrepancy.
 *
 * Frames arrive at camera rate (15-30 fps). They are processed as they come,
 * outside React state; the screens get a snapshot four times a second and
 * the figures subscribe to `poseFeed`, which ticks at 30 Hz only while a
 * figure is on screen. With the camera off, the figures follow a pose built
 * from the encoder angles, so they always move with the knees.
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

import { SessionStats, WindowStats } from '../comparison/LiveComparison';
import { decodeFrame, PoseFrame, Side } from '../pose/landmarks';
import { gaussian, SIMULATED_CAMERA, syntheticPose } from '../pose/syntheticPose';
import { CameraSettings } from '../settings/settings';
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

/** What the 2D and 3D figures draw. */
export interface PoseUpdate {
  /** Camera (or simulated camera) pose, or a pose built from the encoders. */
  frame: PoseFrame;
  /** The frame came from the camera pipeline rather than the encoder fallback. */
  fromCamera: boolean;
  /** Latest encoder angles (NaN when not streaming). */
  encoder: { left: number; right: number };
  /** Knee angles the figures should use instead of the camera's (encoder), or null. */
  kneeOverride: { left: number | null; right: number | null } | null;
  /** Leg the camera measures. */
  measuredSide: Side | null;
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
  session: SessionStats;
  fps: number;
  inferenceMs: number;
  /** The camera runs but sees nobody (or not the legs). */
  noPerson: boolean;
}

export interface MotionContextValue {
  source: CameraSource;
  setSource: (source: CameraSource) => void;
  status: CameraStatus;
  snapshot: MotionSnapshot;
  /** The camera view forwards every page message here. */
  handleCameraMessage: (message: Record<string, unknown>) => void;
  /** Figures subscribe here; the feed runs only while someone listens. */
  subscribePose: (listener: (update: PoseUpdate) => void) => Unsubscribe;
  /** Clears the session agreement statistics (also done when a recording starts). */
  resetComparison: () => void;
  /** Valid (encoder, camera) pairs of the session, for the Bland-Altman scatter. */
  sessionPairs: () => { encoder: readonly number[]; camera: readonly number[] };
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
};

const FEED_MS = 33;
const SNAPSHOT_MS = 250;
const PROCESS_MS = 100;
/** A camera pose older than this is not drawn; the figures fall back to the encoders. */
const STALE_POSE_MS = 500;

const MotionContext = createContext<MotionContextValue | null>(null);

export interface MotionProviderProps {
  children: React.ReactNode;
  /** Random source for the simulated camera (tests). */
  random?: () => number;
}

export const MotionProvider: React.FC<MotionProviderProps> = ({ children, random = Math.random }) => {
  const { client, series, registerCameraBridge, settings, updateSettings } = useTelemetry();
  const camera = settings.camera;
  /** Camera settings for the frame callbacks; updated in an effect and by updateCamera. */
  const cameraRef = useRef(camera);
  const sourceRef = useRef<CameraSource>('off');
  const [pipeline] = useState(() => new MotionPipeline(series));
  const [feed] = useState(() => new Emitter<PoseUpdate>());
  const feedTimer = useRef<ReturnType<typeof setInterval> | null>(null);

  const [source, setSourceState] = useState<CameraSource>('off');
  const [status, setStatus] = useState<CameraStatus>({ state: 'idle', message: '' });
  const [snapshot, setSnapshot] = useState<MotionSnapshot>(EMPTY_SNAPSHOT);

  useEffect(() => {
    cameraRef.current = camera;
  }, [camera]);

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
        }
        break;
      }
      case 'nopose':
        pipeline.noPose(typeof message.t === 'number' ? message.t : Date.now(), Date.now());
        break;
      default:
        break;
    }
  }, [pipeline]);

  /* Encoder packets feed the comparison history. */
  useEffect(() => {
    pipeline.history.reset();
    return client.onPacket((packet) => {
      pipeline.addEncoder(Date.now(), packet.timestampMs, packet.leftAngle, packet.rightAngle);
    });
  }, [client, pipeline]);

  const resetComparison = useCallback(() => pipeline.resetComparison(), [pipeline]);

  /* The recording reads the camera columns and the session agreement from here. */
  useEffect(() => registerCameraBridge({
    columns: (nowMs: number) => pipeline.columns(nowMs),
    agreement: () => pipeline.agreement(),
    resetSession: () => pipeline.resetComparison(),
  }), [registerCameraBridge, pipeline]);

  /* Pairing, the simulated camera and the screen snapshot. */
  useEffect(() => {
    const encoderAt = (side: Side) => {
      const last = series.get(side === 'left' ? 'leftAngle' : 'rightAngle').last();
      return last !== null && Date.now() - last.t < STALE_POSE_MS ? last.v : Number.NaN;
    };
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
      const noisy = (v: number) => (Number.isFinite(v)
        ? v + SIMULATED_CAMERA.biasDeg + gaussian(random) * SIMULATED_CAMERA.noiseDeg
        : 0);
      const frame = syntheticPose(noisy(delayed('left')), noisy(delayed('right')), { timestampMs: t });
      pipeline.processFrame(frame, cameraRef.current, t);
    }, Math.round(1000 / SIMULATED_CAMERA.fps));
    const snap = setInterval(() => {
      const latest = pipeline.latest;
      const side = latest?.side ?? 'left';
      const live = sourceRef.current !== 'off';
      setSnapshot({
        latest: live ? latest : null,
        encoderNow: encoderAt(side),
        pairedDiff: live && pipeline.lastPair !== null && Date.now() - pipeline.lastPair.t < 2000 ? pipeline.lastPair.diff : Number.NaN,
        window: live ? pipeline.comparison.windowStats() : EMPTY_WINDOW,
        session: pipeline.comparison.sessionStats(),
        fps: live ? pipeline.fps() : 0,
        inferenceMs: sourceRef.current === 'phone' ? pipeline.inferenceMs : Number.NaN,
        noPerson: sourceRef.current === 'phone' && pipeline.lastNoPose > (pipeline.lastFrame?.receivedAt ?? 0),
      });
    }, SNAPSHOT_MS);
    return () => {
      clearInterval(process);
      clearInterval(simulate);
      clearInterval(snap);
    };
  }, [pipeline, random, series]);

  /* Pose feed for the figures: only runs while one is subscribed. */
  const tick = useCallback(() => {
    const now = Date.now();
    const enc = (name: 'leftAngle' | 'rightAngle') => {
      const last = series.get(name).last();
      return last !== null && now - last.t < STALE_POSE_MS ? last.v : Number.NaN;
    };
    const encoder = { left: enc('leftAngle'), right: enc('rightAngle') };
    const recent = pipeline.lastFrame !== null && sourceRef.current !== 'off'
      && now - pipeline.lastFrame.receivedAt < STALE_POSE_MS
      ? pipeline.lastFrame.frame
      : null;
    const frame = recent ?? syntheticPose(
      Number.isFinite(encoder.left) ? encoder.left : 0,
      Number.isFinite(encoder.right) ? encoder.right : 0,
      { timestampMs: now },
    );
    const useEncoder = cameraRef.current.kneesFromEncoder && recent !== null;
    feed.emit({
      frame,
      fromCamera: recent !== null,
      encoder,
      kneeOverride: useEncoder
        ? {
          left: Number.isFinite(encoder.left) ? encoder.left : null,
          right: Number.isFinite(encoder.right) ? encoder.right : null,
        }
        : null,
      measuredSide: recent !== null ? pipeline.latest?.side ?? null : null,
    });
  }, [feed, pipeline, series]);

  const subscribePose = useCallback((listener: (update: PoseUpdate) => void) => {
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
    setSourceState(next);
    pipeline.resetSource(Date.now());
    setStatus(next === 'simulated'
      ? { state: 'ready', message: 'Simulated camera: the encoder angle + 2° bias, 1.5° noise, 40 ms delay' }
      : { state: next === 'phone' ? 'loading' : 'idle', message: '' });
  }, [pipeline]);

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
    subscribePose,
    resetComparison,
    sessionPairs,
    camera,
    updateCamera,
  }), [source, setSource, status, snapshot, handleCameraMessage, subscribePose, resetComparison, sessionPairs,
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
