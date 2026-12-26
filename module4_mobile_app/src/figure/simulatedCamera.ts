/**
 * @file simulatedCamera.ts
 * @brief A camera that needs no camera: the synthetic person of libkg.
 *
 * As in the desktop program, its knee angle is the encoder angle with a fixed
 * bias, noise and a delay, so the comparison has something to find. The tests use
 * the same person as a pose with known angles.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { libkg, PERSON_VALUES, SideIndex } from '../../modules/knee-goniometer';
import { LANDMARK_COUNT, PoseFrame } from '../pose/landmarks';

export const SIMULATED_CAMERA = {
  biasDeg: 2,
  noiseDeg: 1.5,
  /** The caller passes the encoder angles of this long ago. */
  delayMs: 40,
  fps: 30,
  width: 640,
  height: 480,
} as const;

/** Normal-ish noise from the sum of uniform draws (deterministic with an injected random). */
export function gaussian(random: () => number = Math.random): number {
  return (random() + random() + random() + random() - 2) * Math.sqrt(3);
}

/** The picture of a person with these knee angles, the left side towards the camera. */
export function simulatedFrame(leftDeg: number, rightDeg: number, timestampMs: number, sitting = false): PoseFrame {
  const { width, height } = SIMULATED_CAMERA;
  const values = new Float64Array(PERSON_VALUES);
  libkg.person(leftDeg, rightDeg, SideIndex.left, sitting ? 1 : 0, width / height, values);
  const world = values.subarray(4 * LANDMARK_COUNT);
  const numbers = Array.from({ length: LANDMARK_COUNT }, (_, i) => i);
  return {
    timestampMs,
    width,
    height,
    image: numbers.map((i) => ({
      x: values[4 * i], y: values[4 * i + 1], z: values[4 * i + 2], visibility: values[4 * i + 3],
    })),
    world: numbers.map((i) => ({ x: world[3 * i], y: world[3 * i + 1], z: world[3 * i + 2] })),
    source: 'simulated',
  };
}
