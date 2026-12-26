/**
 * @file types.ts
 * @brief Data types for recorded sessions.
 */

import { DataSourceKind } from '../data/DataSource';

/** One recorded telemetry packet (one CSV row). */
export interface SessionSample {
  timestampMs: number;
  seq: number;
  leftCount: number;
  rightCount: number;
  leftAngle: number;
  rightAngle: number;
  /**
   * Camera columns, as in the desktop logger: the latest camera sample if it
   * is at most 50 ms old, otherwise empty ('' / NaN / 0).
   */
  cameraSide?: 'left' | 'right' | '';
  cameraAngle?: number;
  cameraAnkle?: number;
  visibility?: number;
  /** 1 when cameraAngle is a valid knee angle. */
  validFlag?: 0 | 1;
}

/** Encoder vs camera agreement over a session (Module 2's session statistics). */
export interface CameraAgreement {
  n: number;
  mae: number;
  rmse: number;
  bias: number;
  sd: number;
  upperLoa: number;
  lowerLoa: number;
  peakFlexion: number;
  peakDiscrepancy: number;
}

/** Angle statistics for one leg over a session (degrees). */
export interface LegSummary {
  min: number;
  max: number;
  mean: number;
  /** Range of motion: max - min. */
  rom: number;
}

/** What the History list shows; saved in the session index. */
export interface SessionSummary {
  /** Unique id; also the CSV file name without extension. */
  id: string;
  fileName: string;
  /** Wall-clock start time (epoch ms). */
  startedAt: number;
  /** Time spent streaming (pauses excluded). */
  durationMs: number;
  sampleCount: number;
  sourceKind: DataSourceKind;
  deviceName: string | null;
  /** null when the session has no samples. */
  left: LegSummary | null;
  right: LegSummary | null;
  lostPackets: number;
  /** true when the recording hit MAX_RECORDING_SAMPLES and stopped adding rows. */
  truncated: boolean;
  /** Code of the person and movement task (issue_10 naming), if chosen. */
  subject?: string | null;
  task?: string | null;
  /** The profile of the person; `subject` is its code. */
  profileId?: string | null;
  /** Camera agreement, when the camera ran during the session. */
  camera?: CameraAgreement | null;
}
