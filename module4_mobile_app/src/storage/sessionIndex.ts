/**
 * @file sessionIndex.ts
 * @brief Validation and recovery helpers for the saved-session index (pure functions).
 *
 * The index file (sessions/index.json) is read back from disk, so its content
 * is treated as untrusted: every entry is rebuilt field by field, and the CSV
 * file name is always derived from a validated id instead of being taken from
 * the file. When the index is lost or damaged, summaries are recomputed from
 * the CSV files themselves.
 */

import { cameraAgreement } from '../comparison/agreement';
import { recordedPairs, summarizeLeg } from '../recording/sessionStats';
import { CameraAgreement, LegSummary, SessionSample, SessionSummary } from '../recording/types';

/**
 * session_YYYYMMDD_HHMMSS, then up to two labels (subject, task: letters,
 * digits and '-', with at least one letter), optionally a _2, _3, ... suffix.
 */
export const SESSION_ID_PATTERN = /^session_(\d{4})(\d{2})(\d{2})_(\d{2})(\d{2})(\d{2})(?:_(?=[A-Za-z0-9-]*[A-Za-z])[A-Za-z0-9-]{1,24}){0,2}(?:_\d+)?$/;

/** Device name shown for sessions rebuilt from their CSV file. */
export const RECOVERED_DEVICE_NAME = 'Recovered';

export function isValidSessionId(id: unknown): id is string {
  return typeof id === 'string' && SESSION_ID_PATTERN.test(id);
}

/** CSV file name of a session. */
export function sessionFileName(id: string): string {
  return `${id}.csv`;
}

/** Session id from a CSV file name, or null if the name is not a session file. */
export function idFromFileName(name: string): string | null {
  if (!name.endsWith('.csv')) {
    return null;
  }
  const id = name.slice(0, -'.csv'.length);
  return isValidSessionId(id) ? id : null;
}

/** Local start time encoded in the id (epoch ms); NaN if the id is invalid. */
export function startedAtFromId(id: string): number {
  const match = SESSION_ID_PATTERN.exec(id);
  if (match === null) {
    return Number.NaN;
  }
  const [year, month, day, hours, minutes, seconds] = match.slice(1, 7).map(Number);
  return new Date(year, month - 1, day, hours, minutes, seconds).getTime();
}

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === 'object' && value !== null && !Array.isArray(value);

const isCount = (value: unknown): value is number =>
  typeof value === 'number' && Number.isFinite(value) && value >= 0;

function sanitizeLeg(raw: unknown): LegSummary | null {
  if (!isRecord(raw)) {
    return null;
  }
  const { min, max, mean, rom } = raw;
  const values = [min, max, mean, rom];
  return values.every((v) => typeof v === 'number' && Number.isFinite(v))
    ? { min: min as number, max: max as number, mean: mean as number, rom: rom as number }
    : null;
}

const AGREEMENT_KEYS: (keyof CameraAgreement)[] = [
  'n', 'mae', 'rmse', 'bias', 'sd', 'upperLoa', 'lowerLoa', 'peakFlexion', 'peakDiscrepancy',
];

function sanitizeAgreement(raw: unknown): CameraAgreement | null {
  if (!isRecord(raw) || !isCount(raw.n) || raw.n === 0) {
    return null;
  }
  const out = {} as CameraAgreement;
  for (const key of AGREEMENT_KEYS) {
    const value = raw[key];
    // JSON turns NaN into null; keep it as NaN.
    out[key] = typeof value === 'number' && Number.isFinite(value) ? value : Number.NaN;
  }
  return out;
}

const sanitizeText = (value: unknown) => (
  typeof value === 'string' && value.length > 0 ? value.slice(0, 64) : null
);

/**
 * Builds a valid summary from a stored index entry, or returns null if the
 * entry cannot be trusted (bad id, missing or invalid numbers, unknown source).
 * Optional display fields that are malformed fall back to safe defaults.
 */
export function sanitizeSummary(raw: unknown): SessionSummary | null {
  if (!isRecord(raw) || !isValidSessionId(raw.id)) {
    return null;
  }
  const {
    id, startedAt, durationMs, sampleCount, lostPackets, sourceKind,
  } = raw;
  if (
    typeof startedAt !== 'number' || !Number.isFinite(startedAt)
    || !isCount(durationMs)
    || !isCount(sampleCount)
    || !isCount(lostPackets)
    || (sourceKind !== 'mock' && sourceKind !== 'bluetooth')
  ) {
    return null;
  }
  return {
    id,
    fileName: sessionFileName(id),
    startedAt,
    durationMs,
    sampleCount,
    sourceKind,
    deviceName: typeof raw.deviceName === 'string' ? raw.deviceName : null,
    left: sanitizeLeg(raw.left),
    right: sanitizeLeg(raw.right),
    lostPackets,
    truncated: raw.truncated === true,
    subject: sanitizeText(raw.subject),
    task: sanitizeText(raw.task),
    camera: sanitizeAgreement(raw.camera),
  };
}

/** Packets missing between consecutive sequence numbers. */
function countLostPackets(samples: readonly SessionSample[]): number {
  let lost = 0;
  for (let i = 1; i < samples.length; i += 1) {
    const gap = samples[i].seq - samples[i - 1].seq - 1;
    if (Number.isFinite(gap) && gap > 0) {
      lost += gap;
    }
  }
  return lost;
}

/**
 * Recomputes a summary from a session's samples, for sessions whose index
 * entry was lost. The source is unknown, so it is labelled as recovered.
 * Camera agreement is recomputed from the recorded camera columns (these
 * rows are not latency-compensated, so it can differ slightly from the
 * statistics saved at the end of the recording).
 */
export function summaryFromSamples(id: string, samples: readonly SessionSample[]): SessionSummary {
  const first = samples.length > 0 ? samples[0].timestampMs : Number.NaN;
  const last = samples.length > 0 ? samples[samples.length - 1].timestampMs : Number.NaN;
  const span = last - first;
  return {
    id,
    fileName: sessionFileName(id),
    startedAt: startedAtFromId(id),
    durationMs: Number.isFinite(span) && span > 0 ? span : 0,
    sampleCount: samples.length,
    sourceKind: 'bluetooth',
    deviceName: RECOVERED_DEVICE_NAME,
    left: summarizeLeg(samples.map((s) => s.leftAngle)),
    right: summarizeLeg(samples.map((s) => s.rightAngle)),
    lostPackets: countLostPackets(samples),
    truncated: false,
    subject: null,
    task: null,
    camera: (() => {
      const pairs = recordedPairs(samples);
      return cameraAgreement(pairs.encoder, pairs.camera);
    })(),
  };
}
