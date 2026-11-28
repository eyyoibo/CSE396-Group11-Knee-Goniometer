/**
 * @file csv.ts
 * @brief Session CSV format.
 *
 * Columns match the first six columns of the desktop logger
 * (module2_interface_rmse/src/csv_logger.py), so files from both modules can
 * be compared directly. The mobile app has no camera, so the camera columns
 * are omitted. File names follow the team's `session_YYYYMMDD_HHMMSS` pattern.
 */

import { SessionSample } from './types';

export const CSV_COLUMNS = [
  'timestamp_ms',
  'seq',
  'left_count',
  'right_count',
  'left_angle',
  'right_angle',
] as const;

const pad2 = (n: number) => String(n).padStart(2, '0');

/** Session id from the local start time: session_YYYYMMDD_HHMMSS. */
export function sessionId(startedAt: number): string {
  const d = new Date(startedAt);
  const date = `${d.getFullYear()}${pad2(d.getMonth() + 1)}${pad2(d.getDate())}`;
  const time = `${pad2(d.getHours())}${pad2(d.getMinutes())}${pad2(d.getSeconds())}`;
  return `session_${date}_${time}`;
}

/** Angles keep 3 decimals (encoder resolution is 0.018 degrees). */
const formatAngle = (value: number) => (Number.isFinite(value) ? value.toFixed(3) : '');

export function samplesToCsv(samples: readonly SessionSample[]): string {
  const rows = samples.map((s) => [
    s.timestampMs,
    s.seq,
    s.leftCount,
    s.rightCount,
    formatAngle(s.leftAngle),
    formatAngle(s.rightAngle),
  ].join(','));
  return `${[CSV_COLUMNS.join(','), ...rows].join('\n')}\n`;
}

/** Parses a session CSV written by samplesToCsv. Throws on an unexpected header. */
export function csvToSamples(text: string): SessionSample[] {
  const lines = text.split(/\r?\n/).filter((line) => line.length > 0);
  if (lines.length === 0 || lines[0] !== CSV_COLUMNS.join(',')) {
    throw new Error('Not a session CSV file (unexpected header).');
  }
  return lines.slice(1).map((line) => {
    const [timestampMs, seq, leftCount, rightCount, leftAngle, rightAngle] = line
      .split(',')
      .map((cell) => (cell === '' ? Number.NaN : Number(cell)));
    return { timestampMs, seq, leftCount, rightCount, leftAngle, rightAngle };
  });
}
