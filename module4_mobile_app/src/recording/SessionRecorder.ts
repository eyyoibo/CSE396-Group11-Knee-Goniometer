/**
 * @file SessionRecorder.ts
 * @brief Collects the packets of one recording session in memory (pure logic).
 *
 * start() is called on the first 'S', add() for every packet while
 * streaming, finish() when the session ends. finish() returns the summary
 * and the samples to be saved, or null if nothing was recorded.
 */

import { MAX_RECORDING_SAMPLES } from '../config/recording';
import { DataSourceKind } from '../data/DataSource';
import { TelemetryData } from '../protocol/packet';
import { sessionId } from './csv';
import { calculateSummary, legSummary } from './summary';
import { CameraAgreement, SessionSample, SessionSummary } from './types';

export interface RecordingInfo {
  startedAt: number;
  sourceKind: DataSourceKind;
  deviceName: string | null;
  subject?: string | null;
  task?: string | null;
  profileId?: string | null;
}

/** The camera columns of one CSV row (see SessionSample). */
export type CameraColumns = Pick<SessionSample, 'cameraSide' | 'cameraAngle' | 'cameraAnkle' | 'visibility' | 'validFlag'>;

export interface FinishedRecording {
  summary: SessionSummary;
  samples: SessionSample[];
}

export class SessionRecorder {
  private info: RecordingInfo | null = null;

  private samples: SessionSample[] = [];

  private truncated = false;

  constructor(private readonly maxSamples: number = MAX_RECORDING_SAMPLES) {}

  get isActive(): boolean {
    return this.info !== null;
  }

  get sampleCount(): number {
    return this.samples.length;
  }

  start(info: RecordingInfo): void {
    this.info = info;
    this.samples = [];
    this.truncated = false;
  }

  add(packet: TelemetryData, camera?: CameraColumns | null): void {
    if (this.info === null) {
      return;
    }
    if (this.samples.length >= this.maxSamples) {
      this.truncated = true;
      return;
    }
    this.samples.push({
      timestampMs: packet.timestampMs,
      seq: packet.sequenceNumber,
      leftCount: packet.leftCount,
      rightCount: packet.rightCount,
      leftAngle: packet.leftAngle,
      rightAngle: packet.rightAngle,
      ...(camera ?? {}),
    });
  }

  /** Ends the session. Returns null (and saves nothing) if no samples were recorded. */
  finish(durationMs: number, lostPackets: number, camera: CameraAgreement | null = null): FinishedRecording | null {
    const { info, samples, truncated } = this;
    this.info = null;
    this.samples = [];
    this.truncated = false;
    if (info === null || samples.length === 0) {
      return null;
    }
    const results = calculateSummary(samples);
    const id = sessionId(info.startedAt, info.subject, info.task);
    return {
      samples,
      summary: {
        id,
        fileName: `${id}.csv`,
        startedAt: info.startedAt,
        durationMs,
        sampleCount: samples.length,
        sourceKind: info.sourceKind,
        deviceName: info.deviceName,
        left: legSummary(results, 0),
        right: legSummary(results, 1),
        lostPackets,
        truncated,
        subject: info.subject ?? null,
        task: info.task ?? null,
        profileId: info.profileId ?? null,
        camera: camera !== null && camera.n > 0 ? camera : null,
      },
    };
  }

  /** Drops the current session without saving it. */
  discard(): void {
    this.info = null;
    this.samples = [];
    this.truncated = false;
  }
}
