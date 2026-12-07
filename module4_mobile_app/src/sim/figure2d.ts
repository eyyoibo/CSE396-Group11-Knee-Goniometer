/**
 * @file figure2d.ts
 * @brief Geometry of the 2D simulation (pure functions, unit-tested).
 *
 * The 2D figure is the camera's whole-body pose redrawn on a clean stage:
 * every landmark moves with the camera image. Only the knees are measured:
 * when the encoders stream, each shank is redrawn from the knee at the
 * encoder angle (Module 2's stick figure, where the encoder legs are solid
 * and the camera leg dashed). Without a camera the pose is built from the
 * encoder angles (src/pose/syntheticPose.ts), so the figure still follows
 * the knees.
 *
 * Screen coordinates: x right, y down, in pixels of the figure's view.
 */

import { LEG, PoseFrame, Side } from '../pose/landmarks';

export interface Vec {
  x: number;
  y: number;
}

export interface Fit {
  scale: number;
  offsetX: number;
  offsetY: number;
}

const sub = (a: Vec, b: Vec): Vec => ({ x: a.x - b.x, y: a.y - b.y });
const len = (v: Vec) => Math.hypot(v.x, v.y);

export function rotate(v: Vec, rad: number): Vec {
  const c = Math.cos(rad);
  const s = Math.sin(rad);
  return { x: v.x * c - v.y * s, y: v.x * s + v.y * c };
}

/** Landmarks in image pixels (aspect preserved). */
export function imagePoints(frame: PoseFrame): Vec[] {
  return frame.image.map((p) => ({ x: p.x * frame.width, y: p.y * frame.height }));
}

/**
 * Scale and offset that put the body in the view: the body length (shoulder
 * to ankle of the better-seen side, about 80 % of a person's height) fills
 * `fill` of the view height (leaving room for the head and a caption), the
 * lowest foot point stands on the ground line and the hips are centred
 * horizontally. Using body length rather than the
 * bounding box keeps the size steady while squatting.
 */
/** Ground line height as a share of the view; the read-out strip sits below it. */
export const GROUND = 0.8;

export function fitBody(frame: PoseFrame, viewW: number, viewH: number, fill = 0.5): Fit {
  const pts = imagePoints(frame);
  const side: Side = frame.image[LEG.left.knee].visibility >= frame.image[LEG.right.knee].visibility ? 'left' : 'right';
  const leg = LEG[side];
  const shoulder = side === 'left' ? 11 : 12;
  const bodyLen = len(sub(pts[shoulder], pts[leg.hip])) + len(sub(pts[leg.hip], pts[leg.knee]))
    + len(sub(pts[leg.knee], pts[leg.ankle]));
  const scale = bodyLen > 1 ? (viewH * fill) / bodyLen : 1;
  const feet = [LEG.left.heel, LEG.left.foot, LEG.left.ankle, LEG.right.heel, LEG.right.foot, LEG.right.ankle]
    .filter((i) => frame.image[i].visibility >= 0.3)
    .map((i) => pts[i].y);
  const lowest = feet.length > 0 ? Math.max(...feet) : pts[leg.ankle].y;
  const hipX = (pts[LEG.left.hip].x + pts[LEG.right.hip].x) / 2;
  return {
    scale,
    offsetX: viewW / 2 - hipX * scale,
    offsetY: viewH * GROUND - lowest * scale,
  };
}

/** Smooths a fit towards a new one (exponential, factor 0..1). */
export function blendFit(prev: Fit | null, next: Fit, factor = 0.2): Fit {
  if (prev === null || !Number.isFinite(prev.scale)) {
    return next;
  }
  return {
    scale: prev.scale + (next.scale - prev.scale) * factor,
    offsetX: prev.offsetX + (next.offsetX - prev.offsetX) * factor,
    offsetY: prev.offsetY + (next.offsetY - prev.offsetY) * factor,
  };
}

export const applyFit = (p: Vec, f: Fit): Vec => ({ x: p.x * f.scale + f.offsetX, y: p.y * f.scale + f.offsetY });

/**
 * Which way the knee bends on screen: +1 when the shank is the thigh turned
 * clockwise (screen coordinates), -1 counter-clockwise. Taken from the
 * camera's own shank when the knee is clearly bent, otherwise from the foot:
 * the shank swings to the side opposite the toes.
 */
export function bendSign(hip: Vec, knee: Vec, ankle: Vec, heel: Vec, toe: Vec): number {
  const u = sub(knee, hip);
  const v = sub(ankle, knee);
  const cross = u.x * v.y - u.y * v.x;
  const sinAngle = len(u) > 0 && len(v) > 0 ? cross / (len(u) * len(v)) : 0;
  if (Math.abs(sinAngle) > Math.sin((10 * Math.PI) / 180)) {
    return Math.sign(cross);
  }
  // Toes point forward; a bending shank moves backwards, away from them.
  const forward = sub(toe, heel);
  const turnedCw = rotate(u, 0.3);
  const dot = (a: Vec, b: Vec) => a.x * b.x + a.y * b.y;
  return dot(turnedCw, forward) < dot(rotate(u, -0.3), forward) ? 1 : -1;
}

/** Ankle position when the shank leaves `knee` at `flexionDeg` from the thigh. */
export function shankAt(hip: Vec, knee: Vec, flexionDeg: number, shankLength: number, sign: number): Vec {
  const u = sub(knee, hip);
  const n = len(u) || 1;
  const d = rotate({ x: u.x / n, y: u.y / n }, sign * (Math.max(0, flexionDeg) * Math.PI) / 180);
  return { x: knee.x + d.x * shankLength, y: knee.y + d.y * shankLength };
}

/** Flexion (deg, 0-150) that puts the shank through `point` (dragging the knee). */
export function flexionTowards(hip: Vec, knee: Vec, point: Vec): number {
  const u = sub(knee, hip);
  const v = sub(point, knee);
  if (len(u) < 1e-6 || len(v) < 1e-6) {
    return 0;
  }
  const cos = (u.x * v.x + u.y * v.y) / (len(u) * len(v));
  const deg = (Math.acos(Math.max(-1, Math.min(1, cos))) * 180) / Math.PI;
  return Math.max(0, Math.min(150, deg));
}

/**
 * SVG path of a protractor arc at `knee` from the thigh's extension (0°)
 * to `flexionDeg`, plus tick segments every 10°.
 */
export function protractor(hip: Vec, knee: Vec, flexionDeg: number, radius: number, sign: number): {
  arc: string;
  ticks: [Vec, Vec][];
  labelAt: Vec;
} {
  const u = sub(knee, hip);
  const n = len(u) || 1;
  const zero = { x: u.x / n, y: u.y / n };
  const sweep = (Math.max(0, Math.min(180, flexionDeg)) * Math.PI) / 180;
  const at = (rad: number, r: number) => {
    const d = rotate(zero, sign * rad);
    return { x: knee.x + d.x * r, y: knee.y + d.y * r };
  };
  const start = at(0, radius);
  const end = at(sweep, radius);
  const large = sweep > Math.PI ? 1 : 0;
  const sweepFlag = sign > 0 ? 1 : 0;
  const arc = sweep < 1e-3 ? '' : `M ${start.x.toFixed(1)} ${start.y.toFixed(1)} A ${radius} ${radius} 0 ${large} ${sweepFlag} ${end.x.toFixed(1)} ${end.y.toFixed(1)}`;
  const ticks: [Vec, Vec][] = [];
  for (let deg = 0; deg <= flexionDeg + 1e-6 && deg <= 180; deg += 10) {
    const r0 = radius - (deg % 30 === 0 ? 7 : 4);
    ticks.push([at((deg * Math.PI) / 180, r0), at((deg * Math.PI) / 180, radius)]);
  }
  return { arc, ticks, labelAt: at(sweep / 2, radius + 16) };
}

export interface Box {
  width: number;
  height: number;
  /** Top of the free area (below the caption). */
  top: number;
  /** Bottom of the free area (above the read-out strip). */
  bottom: number;
}

/**
 * Centre of a knee's angle tag: in front of the knee, on the side opposite
 * the bend (the thigh direction turned by -sign x 90°), `distance` from the
 * knee, and kept wholly inside the free area of the view. In front of the
 * knee it never covers the thigh or the shank, bent or straight.
 */
export function kneeTagAt(hip: Vec, knee: Vec, sign: number, distance: number, tag: { w: number; h: number }, box: Box): Vec {
  const d = sub(knee, hip);
  const n = len(d);
  const thigh = n > 1e-6 ? { x: d.x / n, y: d.y / n } : { x: 0, y: 1 };
  const dir = rotate(thigh, -(sign >= 0 ? 1 : -1) * (Math.PI / 2));
  const x = knee.x + dir.x * (distance + tag.w / 2);
  const y = knee.y + dir.y * (distance + tag.h / 2);
  const clamp = (v: number, lo: number, hi: number) => Math.max(lo, Math.min(hi, v));
  return {
    x: clamp(x, tag.w / 2 + 2, box.width - tag.w / 2 - 2),
    y: clamp(y, box.top + tag.h / 2, box.bottom - tag.h / 2),
  };
}

/** Stacks two overlapping tags around their middle (the first on top), kept in the view. */
export function separateTags(a: Vec, b: Vec, tag: { w: number; h: number }, box: Box): [Vec, Vec] {
  if (Math.abs(a.x - b.x) >= tag.w + 2 || Math.abs(a.y - b.y) >= tag.h + 2) {
    return [a, b];
  }
  const gap = tag.h + 4;
  const mid = Math.max(box.top + tag.h / 2 + gap / 2, Math.min(box.bottom - tag.h / 2 - gap / 2, (a.y + b.y) / 2));
  const x = (a.x + b.x) / 2;
  return [{ x, y: mid - gap / 2 }, { x, y: mid + gap / 2 }];
}
