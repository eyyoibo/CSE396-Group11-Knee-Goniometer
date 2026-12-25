/**
 * @file csv.ts
 * @brief Session CSV format.
 *
 * Columns match the desktop logger exactly, camera columns included, so files
 * from both apps are read by the same analysis scripts; libkg writes the rows
 * of both (core/src/session_csv.c). Files from older app versions (six encoder columns)
 * are still read. File names follow the issue_10 pattern
 * session_YYYYMMDD_HHMMSS[_SUBJECT[_TASK]].
 */

import {
  libkg, ROW_BYTES, ROW_VALUES, SideIndex,
} from '../../modules/knee-goniometer';
import { SessionSample } from './types';

export const ENCODER_COLUMNS = [
  'timestamp_ms',
  'seq',
  'left_count',
  'right_count',
  'left_angle',
  'right_angle',
] as const;

export const CSV_COLUMNS = [
  ...ENCODER_COLUMNS,
  'camera_side',
  'camera_angle',
  'camera_ankle',
  'visibility',
  'valid_flag',
] as const;

/** Letters, digits and '-' only, at most 24 characters (safe in file names). */
export function sanitizeLabel(text: string | null | undefined): string {
  return (text ?? '').trim().replace(/\s+/g, '-').replace(/[^A-Za-z0-9-]/g, '').slice(0, 24);
}

const pad2 = (n: number) => String(n).padStart(2, '0');

/**
 * Session id: session_YYYYMMDD_HHMMSS, followed by the subject and task when
 * given (labels without a letter are left out so they never look like the
 * store's _2, _3 duplicate suffix).
 */
export function sessionId(startedAt: number, subject?: string | null, task?: string | null): string {
  const d = new Date(startedAt);
  const date = `${d.getFullYear()}${pad2(d.getMonth() + 1)}${pad2(d.getDate())}`;
  const time = `${pad2(d.getHours())}${pad2(d.getMinutes())}${pad2(d.getSeconds())}`;
  const labels = [sanitizeLabel(subject), sanitizeLabel(task)].filter((l) => /[A-Za-z]/.test(l));
  return ['session', date, time, ...labels].join('_');
}

/** Rows libkg writes in one call. */
const ROWS_PER_CALL = 512;

const SIDE_INDEX = { left: SideIndex.left, right: SideIndex.right, '': SideIndex.none };

/** Fills one row for libkg; a value that is missing becomes an empty cell. */
function fillRow(row: Float64Array, s: SessionSample): void {
  row[0] = s.timestampMs;
  row[1] = s.seq;
  row[2] = s.leftCount;
  row[3] = s.rightCount;
  row[4] = s.leftAngle;
  row[5] = s.rightAngle;
  row[6] = SIDE_INDEX[s.cameraSide ?? ''];
  row[7] = s.cameraAngle ?? Number.NaN;
  row[8] = s.cameraAnkle ?? Number.NaN;
  row[9] = s.visibility ?? Number.NaN;
  row[10] = s.validFlag ?? 0;
}

/** The file of a session. Angles keep 3 decimals (encoder resolution is 0.018 degrees). */
export function samplesToCsv(samples: readonly SessionSample[]): string {
  const rows = new Float64Array(ROWS_PER_CALL * ROW_VALUES);
  const text = new Uint8Array(ROWS_PER_CALL * ROW_BYTES);
  const parts = [`${CSV_COLUMNS.join(',')}\n`];
  for (let start = 0; start < samples.length; start += ROWS_PER_CALL) {
    const count = Math.min(ROWS_PER_CALL, samples.length - start);
    for (let i = 0; i < count; i += 1) {
      fillRow(rows.subarray(i * ROW_VALUES), samples[start + i]);
    }
    const length = libkg.csvRows(rows, count, text, text.length);
    if (length < 0) {
      throw new Error('The session has a value that does not fit into the CSV file.');
    }
    for (let at = 0; at < length; at += 4096) {
      parts.push(String.fromCharCode(...text.subarray(at, Math.min(length, at + 4096))));
    }
  }
  return parts.join('');
}

const toNumber = (cell: string | undefined) => (cell === undefined || cell === '' ? Number.NaN : Number(cell));

/** Parses a session CSV written by samplesToCsv (or an older encoder-only one). */
export function csvToSamples(text: string): SessionSample[] {
  const lines = text.split(/\r?\n/).filter((line) => line.length > 0);
  const header = lines[0];
  const full = header === CSV_COLUMNS.join(',');
  if (lines.length === 0 || (!full && header !== ENCODER_COLUMNS.join(','))) {
    throw new Error('Not a session CSV file (unexpected header).');
  }
  return lines.slice(1).map((line) => {
    const cells = line.split(',');
    const [timestampMs, seq, leftCount, rightCount, leftAngle, rightAngle] = cells.slice(0, 6).map(toNumber);
    const sample: SessionSample = { timestampMs, seq, leftCount, rightCount, leftAngle, rightAngle };
    // Rows without any camera data stay encoder-only samples.
    const hasCamera = full && cells.slice(6, 10).some((c) => c !== undefined && c !== '');
    if (hasCamera) {
      const side = cells[6];
      sample.cameraSide = side === 'left' || side === 'right' ? side : '';
      sample.cameraAngle = toNumber(cells[7]);
      sample.cameraAnkle = toNumber(cells[8]);
      sample.visibility = toNumber(cells[9]);
      sample.validFlag = cells[10] === '1' ? 1 : 0;
    }
    return sample;
  });
}
