/**
 * @file squats.ts
 * @brief Samples of a person who does squats, for the tests of the movements.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { ANGLE_HIP, ANGLE_KNEE, KneeSource, Sample } from '../../modules/knee-goniometer';

export const HZ = 50;

/** One second of standing, then one squat every 3 s. `zero` is what the device shows for a straight knee. */
export function squats(count: number, depth: number, { startMs = 1.8e12, zero = 0, camera = false } = {}): Float64Array[] {
  return Array.from({ length: (count * 3 + 2) * HZ }, (_, i) => {
    const t = i / HZ - 1;
    const knee = t > 0 && t < count * 3 ? (depth * (1 - Math.cos((2 * Math.PI * t) / 3))) / 2 : 0;
    const sample = new Float64Array(Sample.values);
    sample[Sample.tMs] = startMs + (i * 1000) / HZ;
    [0, 1].forEach((side) => {
      sample[Sample.leftKnee + side] = knee + zero;
      sample[Sample.leftSource + side] = KneeSource.encoder;
      sample[Sample.leftSeen + side] = camera ? 1 : 0;
      sample[Sample.angles + ANGLE_KNEE + side] = knee;
      sample[Sample.angles + ANGLE_HIP + side] = 0.9 * knee;
    });
    sample[Sample.fromCamera] = camera ? 1 : 0;
    return sample;
  });
}

export const joined = (samples: Float64Array[]): Float64Array => {
  const all = new Float64Array(samples.length * Sample.values);
  samples.forEach((sample, i) => all.set(sample, i * Sample.values));
  return all;
};
