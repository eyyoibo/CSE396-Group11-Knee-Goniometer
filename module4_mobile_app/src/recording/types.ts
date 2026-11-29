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
}
