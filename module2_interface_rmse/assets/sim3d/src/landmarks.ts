/**
 * @file landmarks.ts
 * @brief MediaPipe Pose landmark layout and the pose frame passed around the app.
 *
 * MediaPipe Pose (BlazePose) returns 33 landmarks per person. `image` points
 * are normalised to the camera image (x right, y down, 0..1); `world` points
 * are metric (metres) with the origin between the hips, x to the image's
 * right, y down and z away from the camera. "Left" and "right" are always
 * the subject's anatomical sides, as in Module 3.
 */

export const LANDMARK_COUNT = 33;

export const Landmark = {
  nose: 0,
  leftEyeInner: 1,
  leftEye: 2,
  leftEyeOuter: 3,
  rightEyeInner: 4,
  rightEye: 5,
  rightEyeOuter: 6,
  leftEar: 7,
  rightEar: 8,
  mouthLeft: 9,
  mouthRight: 10,
  leftShoulder: 11,
  rightShoulder: 12,
  leftElbow: 13,
  rightElbow: 14,
  leftWrist: 15,
  rightWrist: 16,
  leftPinky: 17,
  rightPinky: 18,
  leftIndex: 19,
  rightIndex: 20,
  leftThumb: 21,
  rightThumb: 22,
  leftHip: 23,
  rightHip: 24,
  leftKnee: 25,
  rightKnee: 26,
  leftAnkle: 27,
  rightAnkle: 28,
  leftHeel: 29,
  rightHeel: 30,
  leftFootIndex: 31,
  rightFootIndex: 32,
} as const;

export type Side = 'left' | 'right';

/** Hip, knee, ankle and foot index of one leg (Module 3's indices 23-28, 31/32). */
export const LEG: Record<Side, { hip: number; knee: number; ankle: number; foot: number; heel: number }> = {
  left: {
    hip: Landmark.leftHip,
    knee: Landmark.leftKnee,
    ankle: Landmark.leftAnkle,
    foot: Landmark.leftFootIndex,
    heel: Landmark.leftHeel,
  },
  right: {
    hip: Landmark.rightHip,
    knee: Landmark.rightKnee,
    ankle: Landmark.rightAnkle,
    foot: Landmark.rightFootIndex,
    heel: Landmark.rightHeel,
  },
};

/** Skeleton edges drawn for the whole body (MediaPipe's POSE_CONNECTIONS). */
export const POSE_CONNECTIONS: readonly (readonly [number, number])[] = [
  [0, 1], [1, 2], [2, 3], [3, 7], [0, 4], [4, 5], [5, 6], [6, 8], [9, 10],
  [11, 12], [11, 13], [13, 15], [15, 17], [15, 19], [15, 21], [17, 19],
  [12, 14], [14, 16], [16, 18], [16, 20], [16, 22], [18, 20],
  [11, 23], [12, 24], [23, 24],
  [23, 25], [24, 26], [25, 27], [26, 28], [27, 29], [28, 30], [29, 31], [30, 32], [27, 31], [28, 32],
];

/** Which body part an edge belongs to, for colouring. */
export function edgeSide(a: number, b: number): Side | 'center' {
  const isLeft = (i: number) => i !== 0 && i % 2 === 1 && i <= 32;
  const isRight = (i: number) => i !== 0 && i % 2 === 0 && i <= 32;
  if (a >= 9 && a <= 10 && b >= 9 && b <= 10) {
    return 'center';
  }
  if (a >= 11 && isLeft(a) && isLeft(b)) {
    return 'left';
  }
  if (a >= 11 && isRight(a) && isRight(b)) {
    return 'right';
  }
  return 'center';
}

export interface ImagePoint {
  x: number;
  y: number;
  z: number;
  visibility: number;
}

export interface WorldPoint {
  x: number;
  y: number;
  z: number;
}

/** One detected (or simulated) pose. */
export interface PoseFrame {
  /** Phone clock (epoch ms) when the frame was captured, before pose estimation. */
  timestampMs: number;
  /** Camera image size in pixels; angles are computed with this aspect ratio. */
  width: number;
  height: number;
  /** 33 normalised image landmarks. */
  image: ImagePoint[];
  /** 33 metric landmarks, or null if the engine gave none. */
  world: WorldPoint[] | null;
  source: 'camera' | 'simulated';
}

/**
 * Decodes the compact frame the camera page posts: `lm` holds x, y, z,
 * visibility for each landmark and `wl` x, y, z. Returns null for a
 * malformed message, so a bad frame is dropped instead of crashing.
 */
export function decodeFrame(message: {
  t?: unknown; w?: unknown; h?: unknown; lm?: unknown; wl?: unknown;
}): PoseFrame | null {
  const { t, w, h, lm, wl } = message;
  if (typeof t !== 'number' || typeof w !== 'number' || typeof h !== 'number') {
    return null;
  }
  if (!Array.isArray(lm) || lm.length !== LANDMARK_COUNT * 4) {
    return null;
  }
  const image: ImagePoint[] = [];
  for (let i = 0; i < LANDMARK_COUNT; i += 1) {
    image.push({ x: lm[i * 4], y: lm[i * 4 + 1], z: lm[i * 4 + 2], visibility: lm[i * 4 + 3] });
  }
  let world: WorldPoint[] | null = null;
  if (Array.isArray(wl) && wl.length === LANDMARK_COUNT * 3) {
    world = [];
    for (let i = 0; i < LANDMARK_COUNT; i += 1) {
      world.push({ x: wl[i * 3], y: wl[i * 3 + 1], z: wl[i * 3 + 2] });
    }
  }
  return { timestampMs: t, width: w, height: h, image, world, source: 'camera' };
}
