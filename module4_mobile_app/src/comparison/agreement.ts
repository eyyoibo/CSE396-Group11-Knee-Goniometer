/**
 * @file agreement.ts
 * @brief Encoder vs camera agreement statistics.
 *
 * The calculation is libkg's (core/src/agreement.c), the same code as in the
 * desktop app, with d_i = theta_camera - theta_encoder over the valid pairs:
 *
 *   MAE  = mean |d_i|          RMSE = sqrt(mean d_i^2)
 *   bias = mean d_i            SD   = sample SD of d_i (n - 1)
 *   95 % limits of agreement   = bias +/- 1.96 SD        (Bland-Altman)
 *   peak discrepancy           = d_i where the encoder reads its maximum
 */

import { libkg } from '../../modules/knee-goniometer';
import { CameraAgreement } from '../recording/types';

/** Paired angles: a list, or an array libkg can read without a copy. */
type Angles = readonly number[] | Float64Array;

/** Number of values libkg writes for one CameraAgreement. */
export const AGREEMENT_VALUES = 9;

/** Reads the statistics libkg wrote into an array. */
export function toAgreement(values: Float64Array): CameraAgreement {
  const [n, mae, rmse, bias, sd, upperLoa, lowerLoa, peakFlexion, peakDiscrepancy] = values;
  return { n, mae, rmse, bias, sd, upperLoa, lowerLoa, peakFlexion, peakDiscrepancy };
}

/**
 * Statistics of paired angles. Pairs with an invalid value are left out;
 * without a valid pair n is 0 and the other values are NaN.
 */
export function agreement(encoder: Angles, camera: Angles): CameraAgreement {
  const own = (values: Angles) => (values instanceof Float64Array ? values : Float64Array.from(values));
  const out = new Float64Array(AGREEMENT_VALUES);
  libkg.agreement(own(encoder), own(camera), Math.min(encoder.length, camera.length), out);
  return toAgreement(out);
}

/** Traffic-light grade of an error in degrees (Module 2: < 3 good, 3-6 fair, > 6 poor). */
export function errorGrade(value: number): 'good' | 'fair' | 'poor' | 'none' {
  if (!Number.isFinite(value)) {
    return 'none';
  }
  const a = Math.abs(value);
  if (a < 3) {
    return 'good';
  }
  return a <= 6 ? 'fair' : 'poor';
}

/**
 * Session agreement (CameraAgreement) of paired encoder and camera angles,
 * or null when there is no valid pair.
 */
export function cameraAgreement(encoder: Angles, camera: Angles): CameraAgreement | null {
  const stats = agreement(encoder, camera);
  return stats.n === 0 ? null : stats;
}
