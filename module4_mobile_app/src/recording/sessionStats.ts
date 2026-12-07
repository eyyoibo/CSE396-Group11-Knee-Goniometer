/**
 * @file sessionStats.ts
 * @brief Session statistics and chart downsampling (pure functions).
 */

import { LegSummary, SessionSample } from './types';

/** Min / max / mean / ROM of the finite values; null if there are none. */
export function summarizeLeg(values: readonly number[]): LegSummary | null {
  let min = Infinity;
  let max = -Infinity;
  let sum = 0;
  let count = 0;
  values.forEach((value) => {
    if (Number.isFinite(value)) {
      min = Math.min(min, value);
      max = Math.max(max, value);
      sum += value;
      count += 1;
    }
  });
  if (count === 0) {
    return null;
  }
  return { min, max, mean: sum / count, rom: max - min };
}

/** One point of a chart line. */
export interface ChartPoint {
  timestampMs: number;
  value: number;
}

/**
 * Min-max decimation of one series for drawing: the samples are split into
 * maxPoints / 2 buckets and each bucket contributes its lowest and highest
 * value, in time order. Both peaks and valleys survive, so a long session
 * shows the full range of motion as a dense band instead of a flat line.
 * Invalid values (NaN) are skipped.
 */
export function minMaxDecimate(
  samples: readonly SessionSample[],
  pick: (s: SessionSample) => number,
  maxPoints: number,
): ChartPoint[] {
  const points = samples
    .filter((s) => Number.isFinite(pick(s)))
    .map((s) => ({ timestampMs: s.timestampMs, value: pick(s) }));
  if (points.length <= maxPoints) {
    return points;
  }
  const buckets = Math.max(1, Math.floor(maxPoints / 2));
  const size = points.length / buckets;
  const out: ChartPoint[] = [];
  for (let b = 0; b < buckets; b += 1) {
    const start = Math.floor(b * size);
    const end = Math.floor((b + 1) * size);
    let minIdx = start;
    let maxIdx = start;
    for (let i = start + 1; i < end; i += 1) {
      if (points[i].value < points[minIdx].value) {
        minIdx = i;
      }
      if (points[i].value > points[maxIdx].value) {
        maxIdx = i;
      }
    }
    const first = Math.min(minIdx, maxIdx);
    const second = Math.max(minIdx, maxIdx);
    out.push(points[first]);
    if (second !== first) {
      out.push(points[second]);
    }
  }
  return out;
}

/**
 * Encoder and camera angle pairs from the recorded rows that carry a valid
 * camera sample; the encoder value is the camera's measured leg.
 */
export function recordedPairs(samples: readonly SessionSample[]): { encoder: number[]; camera: number[] } {
  const encoder: number[] = [];
  const camera: number[] = [];
  samples.forEach((s) => {
    if (s.validFlag !== 1 || s.cameraAngle === undefined || !Number.isFinite(s.cameraAngle)) {
      return;
    }
    const enc = s.cameraSide === 'right' ? s.rightAngle : s.cameraSide === 'left' ? s.leftAngle : Number.NaN;
    if (Number.isFinite(enc)) {
      encoder.push(enc);
      camera.push(s.cameraAngle);
    }
  });
  return { encoder, camera };
}
