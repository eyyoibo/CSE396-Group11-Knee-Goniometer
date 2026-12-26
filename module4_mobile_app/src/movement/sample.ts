/**
 * @file sample.ts
 * @brief One moment of a person as libkg records and scores it (Sample).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { ANGLES, BodyState, KneeSource, Pose, Sample } from '../../modules/knee-goniometer';
import type { BodyUpdate } from '../figure/BodyTracker';

/** The knees come from the device; without one from the camera. */
export function movementSample({ t, pose, encoder, live }: BodyUpdate): Float64Array {
  const sample = new Float64Array(Sample.values);
  const fromCamera = pose[Pose.state] === BodyState.tracking;
  const source = live ? KneeSource.encoder : KneeSource.camera;
  sample[Sample.tMs] = t;
  sample[Sample.leftKnee] = live ? encoder.left : pose[Pose.leftCameraKnee];
  sample[Sample.rightKnee] = live ? encoder.right : pose[Pose.rightCameraKnee];
  sample[Sample.leftSource] = source;
  sample[Sample.rightSource] = source;
  sample[Sample.fromCamera] = fromCamera ? 1 : 0;
  sample[Sample.leftSeen] = fromCamera ? pose[Pose.leftSeen] : 0;
  sample[Sample.rightSeen] = fromCamera ? pose[Pose.rightSeen] : 0;
  sample.set(pose.subarray(Pose.angles, Pose.angles + ANGLES), Sample.angles);
  return sample;
}

/** What measures now. */
export interface Sources {
  device: boolean;
  camera: boolean;
}

/** A knee curve: x in seconds, y left and right in degrees (NaN = not measured). */
export interface KneeTrace {
  x: number[];
  y: [number[], number[]];
}

export const emptyTrace = (): KneeTrace => ({ x: [], y: [[], []] });
