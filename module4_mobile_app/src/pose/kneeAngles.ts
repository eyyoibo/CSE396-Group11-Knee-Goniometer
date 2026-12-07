/**
 * @file kneeAngles.ts
 * @brief Knee and ankle angles from pose landmarks (port of Module 3).
 *
 * Same maths as module3_mediapipe_simulation/src/angle_calculator.py and
 * pose_detector.py:
 *
 *   u = P_hip - P_knee,  v = P_ankle - P_knee          (pixel coordinates)
 *   theta = 180 - arccos( clip(u.v / (|u||v|), -1, 1) )  [deg]
 *
 * so 0 degrees is a straight knee, like the encoder. The ankle angle is
 * theta(knee, ankle, foot index) - 90: + dorsiflexion, - plantarflexion.
 * A leg is valid only if its hip, knee and ankle all have visibility >= 0.6.
 * Only the legs are measured; the other landmarks are used for drawing.
 */

import { ImagePoint, LEG, PoseFrame, Side } from './landmarks';

export const VISIBILITY_THRESHOLD = 0.6;
export const SIDE_SWITCH_MARGIN = 0.15;
export const SIDE_SWITCH_FRAMES = 15;

interface Point2 {
  x: number;
  y: number;
}

/** Flexion at `b` between segments b->a and b->c, in degrees; NaN if a segment has no length. */
export function flexionAngle(a: Point2, b: Point2, c: Point2): number {
  const ux = a.x - b.x;
  const uy = a.y - b.y;
  const vx = c.x - b.x;
  const vy = c.y - b.y;
  const nu = Math.hypot(ux, uy);
  const nv = Math.hypot(vx, vy);
  if (nu < 1e-6 || nv < 1e-6) {
    return Number.NaN;
  }
  const cos = Math.max(-1, Math.min(1, (ux * vx + uy * vy) / (nu * nv)));
  return 180 - (Math.acos(cos) * 180) / Math.PI;
}

/** Ankle angle: + dorsiflexion (toes towards the shin), - plantarflexion. */
export function ankleAngle(knee: Point2, ankle: Point2, foot: Point2): number {
  const flex = flexionAngle(knee, ankle, foot);
  return Number.isFinite(flex) ? flex - 90 : Number.NaN;
}

/** Normalised landmark -> pixels, so a non-square image does not distort the angle. */
export function toPixels(p: ImagePoint, width: number, height: number): Point2 {
  return { x: p.x * width, y: p.y * height };
}

/** Mean visibility of hip, knee and ankle of one leg. */
export function legVisibility(frame: PoseFrame, side: Side): number {
  const leg = LEG[side];
  const pts = [frame.image[leg.hip], frame.image[leg.knee], frame.image[leg.ankle]];
  return pts.reduce((sum, p) => sum + p.visibility, 0) / pts.length;
}

export interface LegMeasurement {
  side: Side;
  /** Knee flexion (deg); NaN when the leg is not visible enough. */
  knee: number;
  /** Ankle angle (deg); NaN when the foot is not visible enough. */
  ankle: number;
  /** Mean visibility of hip, knee and ankle. */
  visibility: number;
  /** Hip, knee and ankle all reached the visibility threshold. */
  valid: boolean;
}

/** Measures one leg of a frame. */
export function measureLeg(frame: PoseFrame, side: Side, threshold = VISIBILITY_THRESHOLD): LegMeasurement {
  const leg = LEG[side];
  const { width, height } = frame;
  const hip = frame.image[leg.hip];
  const knee = frame.image[leg.knee];
  const ankle = frame.image[leg.ankle];
  const foot = frame.image[leg.foot];
  const valid = [hip, knee, ankle].every((p) => p.visibility >= threshold);
  const kneeAngle = valid
    ? flexionAngle(toPixels(hip, width, height), toPixels(knee, width, height), toPixels(ankle, width, height))
    : Number.NaN;
  const ankleValid = valid && foot.visibility >= threshold;
  return {
    side,
    knee: kneeAngle,
    ankle: ankleValid
      ? ankleAngle(toPixels(knee, width, height), toPixels(ankle, width, height), toPixels(foot, width, height))
      : Number.NaN,
    visibility: legVisibility(frame, side),
    valid: valid && Number.isFinite(kneeAngle),
  };
}

/**
 * Picks the leg that faces the camera in a side view (Module 3's
 * select_camera_facing_side): the side with the higher mean visibility,
 * kept until the other side is more visible by `margin` for `frames`
 * consecutive frames, so the measured leg does not flicker.
 */
export class SideSelector {
  private current: Side | null = null;

  private votes = 0;

  constructor(
    private readonly margin = SIDE_SWITCH_MARGIN,
    private readonly frames = SIDE_SWITCH_FRAMES,
  ) {}

  reset(): void {
    this.current = null;
    this.votes = 0;
  }

  get side(): Side | null {
    return this.current;
  }

  update(frame: PoseFrame): Side {
    const left = legVisibility(frame, 'left');
    const right = legVisibility(frame, 'right');
    const best: Side = left >= right ? 'left' : 'right';
    const scores = { left, right };
    if (this.current === null) {
      this.current = best;
    } else if (best !== this.current && scores[best] - scores[this.current] >= this.margin) {
      this.votes += 1;
      if (this.votes >= Math.max(1, this.frames)) {
        this.current = best;
        this.votes = 0;
      }
    } else {
      this.votes = 0;
    }
    return this.current;
  }
}
