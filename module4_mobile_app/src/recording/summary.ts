/**
 * @file summary.ts
 * @brief The results of a recording as libkg calculates them for all programs
 *        (core/src/session_summary.c).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { libkg, ROW_VALUES, Summary, SUMMARY_WORK } from '../../modules/knee-goniometer';
import { toAgreement } from '../comparison/agreement';
import { fillRow } from './csv';
import type { CameraAgreement, LegSummary, SessionSample } from './types';

/** Values of Summary. */
export function calculateSummary(samples: readonly SessionSample[]): Float64Array {
  const rows = new Float64Array(samples.length * ROW_VALUES);
  const out = new Float64Array(Summary.values);
  samples.forEach((sample, i) => fillRow(rows.subarray(i * ROW_VALUES), sample));
  libkg.sessionSummary(rows, samples.length, new Float64Array(samples.length * SUMMARY_WORK), out);
  return out;
}

/** One leg (0 left, 1 right); null if it has no valid angle. */
export function legSummary(summary: Float64Array, side: 0 | 1): LegSummary | null {
  const [count, min, max, mean, rom] = summary.subarray(Summary.legs + 6 * side);
  return count === 0 ? null : { min, max, mean, rom };
}

/** Encoder against camera; null if there is no valid pair. */
export function agreementSummary(summary: Float64Array): CameraAgreement | null {
  const stats = toAgreement(summary.subarray(Summary.agreement));
  return stats.n === 0 ? null : stats;
}
