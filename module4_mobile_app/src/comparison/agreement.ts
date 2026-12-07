/**
 * @file agreement.ts
 * @brief Encoder vs camera agreement statistics (port of Module 2).
 *
 * Same definitions as module2_interface_rmse/src/analysis_engine.py, with
 * d_i = theta_camera - theta_encoder over the valid pairs:
 *
 *   MAE  = mean |d_i|          RMSE = sqrt(mean d_i^2)
 *   bias = mean d_i            SD   = sample SD of d_i (n - 1)
 *   95 % limits of agreement   = bias +/- 1.96 SD        (Bland-Altman)
 *   peak discrepancy           = d_i where the encoder reads its maximum
 */

import { CameraAgreement } from '../recording/types';

export interface PairStats {
  n: number;
  mae: number;
  rmse: number;
  bias: number;
}

export interface BlandAltman {
  n: number;
  bias: number;
  sd: number;
  upperLoa: number;
  lowerLoa: number;
}

export interface PeakDiscrepancy {
  peakFlexion: number;
  discrepancy: number;
  absDiscrepancy: number;
}

const NAN = Number.NaN;

function validPairs(encoder: readonly number[], camera: readonly number[]): number[] {
  const diffs: number[] = [];
  const n = Math.min(encoder.length, camera.length);
  for (let i = 0; i < n; i += 1) {
    if (Number.isFinite(encoder[i]) && Number.isFinite(camera[i])) {
      diffs.push(camera[i] - encoder[i]);
    }
  }
  return diffs;
}

export function pairStats(encoder: readonly number[], camera: readonly number[]): PairStats {
  const d = validPairs(encoder, camera);
  if (d.length === 0) {
    return { n: 0, mae: NAN, rmse: NAN, bias: NAN };
  }
  let abs = 0;
  let sq = 0;
  let sum = 0;
  d.forEach((x) => {
    abs += Math.abs(x);
    sq += x * x;
    sum += x;
  });
  return { n: d.length, mae: abs / d.length, rmse: Math.sqrt(sq / d.length), bias: sum / d.length };
}

export function blandAltman(encoder: readonly number[], camera: readonly number[]): BlandAltman {
  const d = validPairs(encoder, camera);
  if (d.length === 0) {
    return { n: 0, bias: NAN, sd: NAN, upperLoa: NAN, lowerLoa: NAN };
  }
  const bias = d.reduce((a, b) => a + b, 0) / d.length;
  const sd = d.length > 1
    ? Math.sqrt(d.reduce((a, x) => a + (x - bias) ** 2, 0) / (d.length - 1))
    : 0;
  return { n: d.length, bias, sd, upperLoa: bias + 1.96 * sd, lowerLoa: bias - 1.96 * sd };
}

export function peakDiscrepancy(encoder: readonly number[], camera: readonly number[]): PeakDiscrepancy {
  let best = -1;
  const n = Math.min(encoder.length, camera.length);
  for (let i = 0; i < n; i += 1) {
    if (Number.isFinite(encoder[i]) && Number.isFinite(camera[i]) && (best < 0 || encoder[i] > encoder[best])) {
      best = i;
    }
  }
  if (best < 0) {
    return { peakFlexion: NAN, discrepancy: NAN, absDiscrepancy: NAN };
  }
  const discrepancy = camera[best] - encoder[best];
  return { peakFlexion: encoder[best], discrepancy, absDiscrepancy: Math.abs(discrepancy) };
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
export function cameraAgreement(encoder: readonly number[], camera: readonly number[]): CameraAgreement | null {
  const stats = pairStats(encoder, camera);
  if (stats.n === 0) {
    return null;
  }
  const ba = blandAltman(encoder, camera);
  const peak = peakDiscrepancy(encoder, camera);
  return {
    n: stats.n,
    mae: stats.mae,
    rmse: stats.rmse,
    bias: stats.bias,
    sd: ba.sd,
    upperLoa: ba.upperLoa,
    lowerLoa: ba.lowerLoa,
    peakFlexion: peak.peakFlexion,
    peakDiscrepancy: peak.discrepancy,
  };
}

