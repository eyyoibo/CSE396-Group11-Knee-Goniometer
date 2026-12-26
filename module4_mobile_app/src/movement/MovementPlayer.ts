/**
 * @file MovementPlayer.ts
 * @brief Plays a movement as a 3D figure, in its own tempo with a rest in between,
 *        and shows a person beside it from the same side.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { ANGLES, MovementKind, Pose } from '../../modules/knee-goniometer';
import type { FigureMessage } from '../../web/figure3d/figures';
import { liveFigure } from '../components/figure/Figure3D';
import type { BodyUpdate } from '../figure/BodyTracker';
import type { Movement } from './movement';

/** Between two repetitions, as on the desktop. */
const REST_S = 0.8;
/** After a pause of the app the figure goes on where it was. */
const LONGEST_STEP_S = 0.25;

const numberOrNull = (deg: number) => (Number.isFinite(deg) ? deg : null);

export class MovementPlayer {
  paused = false;
  slow = false;
  private seconds = 0;
  private last = Number.NaN;
  private readonly pose = new Float64Array(ANGLES);

  constructor(readonly movement: Movement) {}

  /** The figure at this moment. */
  step(now: number, title = ''): FigureMessage {
    const { movement, pose } = this;
    const passed = Number.isFinite(this.last) ? Math.min((now - this.last) / 1000, LONGEST_STEP_S) : 0;
    this.last = now;
    if (!this.paused && movement.kind !== MovementKind.hold) {
      this.seconds = (this.seconds + passed * (this.slow ? 0.5 : 1)) % (movement.durationS + REST_S);
    }
    movement.poseAt(Math.min(1, this.seconds / movement.durationS), pose);
    return {
      angles: Array.from(pose),
      nearSide: movement.nearSide,
      fromFront: false, // a movement is copied from the side
      sitting: movement.sitting,
      labels: movement.kneeLabels(pose).map(numberOrNull),
      cameraLeg: null,
      title,
      message: '',
    };
  }
}

/** The person who does the movement, seen like the figure to copy; `labels` are the measured knees. */
export function personFigure(update: BodyUpdate, movement: Movement | null, labels: number[], title: string): FigureMessage {
  const measured = labels.some(Number.isFinite) || update.pose[Pose.state] !== 0;
  const live = liveFigure(update, title);
  return {
    ...live,
    nearSide: movement?.nearSide ?? live.nearSide,
    fromFront: false,
    sitting: measured ? movement?.sitting ?? live.sitting : live.sitting, // without a measurement it rests
    labels: labels.map(numberOrNull),
    cameraLeg: null,
  };
}
