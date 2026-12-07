/**
 * @file syntheticPose.ts
 * @brief Builds a full 33-landmark side-view pose from two knee angles.
 *
 * Used in three places:
 * - the simulated camera (no phone camera needed): the knee angle is the
 *   encoder angle plus a bias, noise and a delay, as Module 2's simulated
 *   camera does;
 * - the 2D and 3D figures when no camera is running, so they still move
 *   with the encoders;
 * - the unit tests, as poses with known angles.
 *
 * Squat kinematics in the sagittal plane (x forward, y up, metres), per leg
 * with knee flexion theta and shank tilt alpha = 0.4 theta:
 *   knee  = hip + L_thigh (sin(theta - alpha), -cos(theta - alpha))
 *   ankle = knee + L_shank (-sin(alpha), -cos(alpha))
 * so the angle between thigh and shank is exactly theta. The trunk leans
 * forward by 0.45 theta and the arms reach forward for balance.
 *
 * In the frame the subject faces the image's left with the left side towards
 * the camera (z < 0), which is how a real, unmirrored body looks from that
 * side; facing right with the left side near would be a mirror image, and
 * the 3D character could not take that pose. The skeleton's forward +x
 * therefore maps to image -x.
 */

import { ImagePoint, Landmark, LANDMARK_COUNT, PoseFrame, Side, WorldPoint } from './landmarks';

const L = {
  thigh: 0.45,
  shank: 0.43,
  foot: 0.2,
  trunk: 0.52,
  neck: 0.12,
  upperArm: 0.3,
  forearm: 0.27,
  hand: 0.08,
  hipHalfWidth: 0.1,
  shoulderHalfWidth: 0.18,
};

const DEG = Math.PI / 180;

interface P3 {
  x: number;
  y: number;
  z: number;
}

const add = (a: P3, b: P3): P3 => ({ x: a.x + b.x, y: a.y + b.y, z: a.z + b.z });
const dir = (angleFromDown: number, length: number, z = 0): P3 => ({
  x: Math.sin(angleFromDown) * length,
  y: -Math.cos(angleFromDown) * length,
  z,
});

export interface SyntheticPoseOptions {
  timestampMs: number;
  width?: number;
  height?: number;
  /** Visibility of the far (right) leg; the near leg is 0.98. */
  farVisibility?: number;
  source?: PoseFrame['source'];
}

const sanitize = (deg: number) => (Number.isFinite(deg) ? Math.max(0, Math.min(150, deg)) : 0);

/** Joint positions (metres, y up, ground at 0) of a squat with the given knee angles. */
export function squatSkeleton(leftKneeDeg: number, rightKneeDeg: number): Record<string, P3> {
  const knees: Record<Side, number> = { left: sanitize(leftKneeDeg) * DEG, right: sanitize(rightKneeDeg) * DEG };
  const legHeight = (theta: number) => {
    const alpha = 0.4 * theta;
    return L.thigh * Math.cos(theta - alpha) + L.shank * Math.cos(alpha) + 0.08;
  };
  const mean = (knees.left + knees.right) / 2;
  const hipY = (legHeight(knees.left) + legHeight(knees.right)) / 2;
  // Keep the feet roughly in place: the hips move back as the knees bend.
  // With the ankle at x = 0: knee.x = L_shank sin(alpha), hip.x = knee.x - L_thigh sin(theta - alpha).
  const hipX = L.shank * Math.sin(0.4 * mean) - L.thigh * Math.sin(0.6 * mean);
  const pelvis: P3 = { x: hipX, y: hipY, z: 0 };
  const joints: Record<string, P3> = {};
  (['left', 'right'] as Side[]).forEach((side) => {
    const z = side === 'left' ? -L.hipHalfWidth : L.hipHalfWidth;
    const theta = knees[side];
    const alpha = 0.4 * theta;
    const hip = add(pelvis, { x: 0, y: 0, z });
    const knee = add(hip, dir(theta - alpha, L.thigh));
    const ankle = add(knee, dir(-alpha, L.shank));
    joints[`${side}Hip`] = hip;
    joints[`${side}Knee`] = knee;
    joints[`${side}Ankle`] = ankle;
    joints[`${side}Heel`] = add(ankle, { x: -0.06, y: -0.06, z: 0 });
    joints[`${side}Foot`] = add(ankle, { x: L.foot, y: -0.07, z: 0 });
  });
  const lean = 0.45 * mean;
  const neckBase = add(pelvis, { x: Math.sin(lean) * L.trunk, y: Math.cos(lean) * L.trunk, z: 0 });
  const reach = Math.min(1.6, 0.9 * mean);
  (['left', 'right'] as Side[]).forEach((side) => {
    const z = side === 'left' ? -L.shoulderHalfWidth : L.shoulderHalfWidth;
    const shoulder = add(neckBase, { x: 0, y: -0.02, z });
    const elbow = add(shoulder, dir(reach, L.upperArm, side === 'left' ? -0.02 : 0.02));
    const wrist = add(elbow, dir(reach + 0.25 * (1 - mean / 2.6), L.forearm));
    joints[`${side}Shoulder`] = shoulder;
    joints[`${side}Elbow`] = elbow;
    joints[`${side}Wrist`] = wrist;
    const hand = add(wrist, dir(reach + 0.2, L.hand));
    joints[`${side}Index`] = hand;
    joints[`${side}Pinky`] = add(hand, { x: -0.02, y: 0.005, z: side === 'left' ? -0.015 : 0.015 });
    joints[`${side}Thumb`] = add(wrist, { x: 0.04, y: 0.02, z: 0 });
  });
  const head = add(neckBase, { x: Math.sin(lean * 0.6) * (L.neck + 0.1), y: Math.cos(lean * 0.6) * (L.neck + 0.1), z: 0 });
  joints.head = head;
  return joints;
}

/**
 * A full PoseFrame of a squat. Image points are an orthographic side view
 * scaled to the image; world points are MediaPipe-style (origin between the
 * hips, y down, z away from the camera).
 */
export function syntheticPose(leftKneeDeg: number, rightKneeDeg: number, options: SyntheticPoseOptions): PoseFrame {
  const width = options.width ?? 640;
  const height = options.height ?? 480;
  const farVis = options.farVisibility ?? 0.8;
  const j = squatSkeleton(leftKneeDeg, rightKneeDeg);
  const pts: P3[] = new Array(LANDMARK_COUNT);
  const vis: number[] = new Array(LANDMARK_COUNT).fill(0.98);
  const set = (i: number, p: P3, v = 0.98) => {
    pts[i] = p;
    vis[i] = v;
  };
  const face = (dx: number, dy: number, dz: number) => add(j.head, { x: dx, y: dy, z: dz });
  set(Landmark.nose, face(0.1, -0.01, 0));
  set(Landmark.leftEyeInner, face(0.085, 0.03, -0.015));
  set(Landmark.leftEye, face(0.08, 0.03, -0.03));
  set(Landmark.leftEyeOuter, face(0.07, 0.03, -0.045));
  set(Landmark.rightEyeInner, face(0.085, 0.03, 0.015), 0.9);
  set(Landmark.rightEye, face(0.08, 0.03, 0.03), 0.9);
  set(Landmark.rightEyeOuter, face(0.07, 0.03, 0.045), 0.9);
  set(Landmark.leftEar, face(0, 0.01, -0.075));
  set(Landmark.rightEar, face(0, 0.01, 0.075), 0.7);
  set(Landmark.mouthLeft, face(0.085, -0.05, -0.02));
  set(Landmark.mouthRight, face(0.085, -0.05, 0.02), 0.9);
  (['left', 'right'] as Side[]).forEach((side) => {
    const far = side === 'right';
    const v = far ? farVis : 0.98;
    const o = (name: string) => j[`${side}${name}`];
    const idx = (name: string) => (Landmark as Record<string, number>)[`${side}${name}`];
    set(idx('Shoulder'), o('Shoulder'), far ? Math.max(0.6, farVis) : 0.98);
    set(idx('Elbow'), o('Elbow'), far ? Math.max(0.5, farVis - 0.1) : 0.97);
    set(idx('Wrist'), o('Wrist'), far ? Math.max(0.5, farVis - 0.1) : 0.96);
    set(idx('Pinky'), o('Pinky'), far ? 0.5 : 0.9);
    set(idx('Index'), o('Index'), far ? 0.5 : 0.9);
    set(idx('Thumb'), o('Thumb'), far ? 0.5 : 0.9);
    set(idx('Hip'), o('Hip'), v);
    set(idx('Knee'), o('Knee'), v);
    set(idx('Ankle'), o('Ankle'), v);
    set(idx('Heel'), o('Heel'), v);
    set(idx('FootIndex'), o('Foot'), v);
  });

  // Orthographic side view (forward = image left): about 1.9 m of scene height fills 80 % of the image.
  const ppm = (height * 0.8) / 1.9;
  const midX = (j.leftHip.x + j.leftAnkle.x) / 2;
  const image: ImagePoint[] = pts.map((p, i) => ({
    x: (width / 2 - (p.x - midX) * ppm) / width,
    y: (height * 0.94 - p.y * ppm) / height,
    z: p.z,
    visibility: vis[i],
  }));
  const hipMid = { x: (j.leftHip.x + j.rightHip.x) / 2, y: (j.leftHip.y + j.rightHip.y) / 2 };
  const world: WorldPoint[] = pts.map((p) => ({ x: -(p.x - hipMid.x), y: -(p.y - hipMid.y), z: p.z }));
  return {
    timestampMs: options.timestampMs,
    width,
    height,
    image,
    world,
    source: options.source ?? 'simulated',
  };
}

/** Normal-ish noise from the sum of uniform draws (deterministic with an injected random). */
export function gaussian(random: () => number = Math.random): number {
  return (random() + random() + random() + random() - 2) * Math.sqrt(3);
}

/**
 * Module 2's simulated camera: copies the encoder with a fixed bias, noise
 * and delay. The caller passes the encoder angles of `delayMs` ago.
 */
export const SIMULATED_CAMERA = {
  biasDeg: 2,
  noiseDeg: 1.5,
  delayMs: 40,
  fps: 30,
} as const;
