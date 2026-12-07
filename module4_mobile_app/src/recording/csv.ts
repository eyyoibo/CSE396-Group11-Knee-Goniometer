/**
 * @file csv.ts
 * @brief Session CSV format.
 *
 * Columns match the desktop logger (module2_interface_rmse/src/csv_logger.py)
 * exactly, camera columns included, so files from both apps are read by the
 * same analysis scripts. Files from older app versions (six encoder columns)
 * are still read. File names follow the issue_10 pattern
 * session_YYYYMMDD_HHMMSS[_SUBJECT[_TASK]].
 */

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

/** Angles keep 3 decimals (encoder resolution is 0.018 degrees). */
const formatAngle = (value: number) => (Number.isFinite(value) ? value.toFixed(3) : '');

const formatVisibility = (value: number | undefined) => (
  value !== undefined && Number.isFinite(value) ? value.toFixed(3) : ''
);

export function samplesToCsv(samples: readonly SessionSample[]): string {
  const rows = samples.map((s) => [
    s.timestampMs,
    s.seq,
    s.leftCount,
    s.rightCount,
    formatAngle(s.leftAngle),
    formatAngle(s.rightAngle),
    s.cameraSide ?? '',
    formatAngle(s.cameraAngle ?? Number.NaN),
    formatAngle(s.cameraAnkle ?? Number.NaN),
    formatVisibility(s.visibility),
    s.validFlag ?? 0,
  ].join(','));
  return `${[CSV_COLUMNS.join(','), ...rows].join('\n')}\n`;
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
