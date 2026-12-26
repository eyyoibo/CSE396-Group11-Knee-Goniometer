/**
 * @file BodyTracker.ts
 * @brief The pose the 2D figure, the 3D figure and the movements share.
 *
 * libkg makes it from the camera frames and the encoder angles (kg/side_pose.h,
 * kg/figure2d.h): joint limits, smoothing, a calm resting pose when nobody is seen.
 * Here is only decided what goes in, by the rules of the desktop program's window.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Body, BodyState, CameraEvent, Kind, libkg, newState, Pose, State } from '../../modules/knee-goniometer';
import { LANDMARK_COUNT, PoseFrame, Side } from '../pose/landmarks';
import type { CameraSample } from '../state/motionPipeline';

/** An encoder angle or a camera frame older than this is not shown any more. */
export const STALE_MS = 500;
/** So long nobody is seen before the figures say so. */
export const LOST_MS = 1000;

export const NOBODY = 'Nobody in the picture. Head to feet must be visible.';
export const NO_PICTURES = 'The camera sends no pictures.';
export const NEEDS_BOARD = 'The simulated camera needs a connected board.';

export interface BodyInput {
  /** NaN = no recent packet. */
  encoder: Record<Side, number>;
  camera: 'off' | 'phone' | 'simulated';
  /** The measured leg of the camera. */
  latest: CameraSample | null;
  kneesFromEncoder: boolean;
  sitting: boolean;
  /** The figures are seen from the front instead of from the side. */
  fromFront: boolean;
}

/** What is drawn now. The arrays belong to the tracker: they are only valid until the next update. */
export interface BodyUpdate {
  t: number;
  /** For libkg.figureLayout(). */
  body: State;
  /** Values of Pose: joint angles, state, seen legs, near side. */
  pose: Float64Array;
  encoder: Record<Side, number>;
  live: boolean;
  kneesFromEncoder: boolean;
  /** Angles written at the knees, left and right; NaN = not measured. */
  labels: [number, number];
  /** Angle of the camera's leg, drawn beside the encoder's; NaN = none. */
  cameraKnee: [number, number];
  sitting: boolean;
  fromFront: boolean;
  /** Why the figure does not move, or ''. */
  note: string;
  /** The latest picture of the camera while it is recent. */
  frame: PoseFrame | null;
  measuredSide: Side | null;
}

export class BodyTracker {
  private readonly body = newState(Kind.body);
  private readonly input = new Float64Array(Body.values);
  private readonly pose = new Float64Array(Pose.values);
  /** Not shown yet; 'nobody' = the camera looked and saw nobody. */
  private next: PoseFrame | 'nobody' | null = null;
  private frame: PoseFrame | null = null;
  private frameAt = Number.NaN;
  private personAt = Number.NEGATIVE_INFINITY;
  private updatedAt = Number.NEGATIVE_INFINITY;
  private sitting = false;

  constructor() {
    libkg.bodyInit(this.body);
  }

  /** A frame of the camera, or null if nobody is in it. */
  addFrame(frame: PoseFrame | null, now: number): void {
    this.next = frame ?? 'nobody';
    this.frame = frame;
    this.frameAt = now;
  }

  /** Forgets the person of another camera. */
  cameraChanged(): void {
    this.next = null;
    this.frame = null;
    this.frameAt = Number.NaN;
  }

  update(now: number, { encoder, camera, latest, kneesFromEncoder, sitting, fromFront }: BodyInput): BodyUpdate {
    const { input, pose, body } = this;
    const resting = now - this.updatedAt > STALE_MS; // no figure was on the screen
    const live = Number.isFinite(encoder.left) || Number.isFinite(encoder.right);
    if (sitting !== this.sitting) {
      this.sitting = sitting;
      libkg.bodySitting(body, sitting ? 1 : 0);
    }
    if (resting) {
      libkg.bodyReset(body);
      this.personAt = now;
      if (now - this.frameAt > STALE_MS) {
        this.next = null;
      }
    }
    this.updatedAt = now;

    const { next } = this;
    this.next = null;
    input[Body.leftKnee] = encoder.left;
    input[Body.rightKnee] = encoder.right;
    input[Body.fromEncoders] = kneesFromEncoder ? 1 : 0;
    input[Body.fromFront] = fromFront ? 1 : 0;
    if (camera === 'off') {
      input[Body.camera] = CameraEvent.off;
    } else if (next === null) {
      input[Body.camera] = CameraEvent.noNewFrame;
    } else if (next === 'nobody') {
      input[Body.camera] = CameraEvent.noPerson;
    } else {
      input[Body.camera] = CameraEvent.person;
      input[Body.aspect] = next.width / next.height;
      input[Body.hasWorld] = next.world === null ? 0 : 1;
      for (let i = 0; i < LANDMARK_COUNT; i += 1) {
        const p = next.image[i];
        input.set([p.x, p.y, p.z, p.visibility], Body.image + 4 * i);
        if (next.world !== null) {
          input.set([next.world[i].x, next.world[i].y, next.world[i].z], Body.world + 3 * i);
        }
      }
    }
    libkg.bodyUpdate(body, now, input, pose);
    libkg.figureUpdate(body, now, input);

    if (pose[Pose.state] === BodyState.tracking) {
      this.personAt = now;
    }
    const recent = camera !== 'off' && now - this.frameAt < STALE_MS;
    const lost = camera !== 'off' && Number.isFinite(this.frameAt) && now - this.personAt > LOST_MS;
    // The camera's leg is drawn beside the encoder's, not instead of it.
    const ghost = recent && kneesFromEncoder && live && latest !== null && latest.valid ? latest : null;
    const label = (side: Side, cameraKnee: number) => (kneesFromEncoder && live ? encoder[side] : pose[cameraKnee]);
    return {
      t: now,
      body,
      pose,
      encoder,
      live,
      kneesFromEncoder,
      labels: [label('left', Pose.leftCameraKnee), label('right', Pose.rightCameraKnee)],
      cameraKnee: [
        ghost?.side === 'left' ? ghost.kneeSmooth : Number.NaN, ghost?.side === 'right' ? ghost.kneeSmooth : Number.NaN,
      ],
      sitting,
      fromFront,
      note: !lost ? '' : camera === 'simulated' && !live ? NEEDS_BOARD : now - this.frameAt > LOST_MS ? NO_PICTURES : NOBODY,
      frame: recent ? this.frame : null,
      measuredSide: recent && this.frame !== null ? latest?.side ?? null : null,
    };
  }
}
