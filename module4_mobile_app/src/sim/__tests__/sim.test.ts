/**
 * @file sim.test.ts
 * @brief 3D retargeting on a small Rigify-like skeleton and the 2D figure geometry.
 */

import { Bone, Quaternion, Vector3 } from 'three';

import { Landmark, LEG } from '../../pose/landmarks';
import { syntheticPose } from '../../pose/syntheticPose';
import {
  applyFit,
  bendSign,
  blendFit,
  fitBody,
  GROUND,
  kneeTagAt,
  separateTags,
  flexionTowards,
  imagePoints,
  protractor,
  rotate,
  shankAt,
} from '../figure2d';
import { basisRotation, limbHinge, Retargeter, rotateAbout, segmentFlexion, toScene } from '../retarget';

/** Bone at `pos` in its parent, whose +y is turned onto `dir` (parent frame). */
function bone(name: string, parent: Bone | null, pos: [number, number, number], dir?: Vector3): Bone {
  const b = new Bone();
  b.name = name;
  b.position.set(...pos);
  if (dir !== undefined) {
    b.quaternion.copy(new Quaternion().setFromUnitVectors(new Vector3(0, 1, 0), dir.normalize()));
  }
  parent?.add(b);
  return b;
}

/** Hips, spine, arms and legs, all bones along +y like Blender's export. */
function makeRig(sanitized = false): Bone {
  const hips = bone('hips', null, [0, 1, 0]);
  const chest = bone('chest', hips, [0, 0.2, 0]);
  const neck = bone('neck', chest, [0, 0.3, 0]);
  bone('head', neck, [0, 0.1, 0]);
  (['L', 'R'] as const).forEach((side) => {
    // GLTFLoader turns "thigh.L" into "thighL"; the retargeter must accept both.
    const s = sanitized ? side : `.${side}`;
    const x = side === 'L' ? 1 : -1;
    const upper = bone(`upper_arm${s}`, chest, [0.15 * x, 0.25, 0], new Vector3(x, 0, 0));
    const fore = bone(`forearm${s}`, upper, [0, 0.3, 0]);
    bone(`hand${s}`, fore, [0, 0.25, 0]);
    const thigh = bone(`thigh${s}`, hips, [0.1 * x, 0, 0], new Vector3(0, -1, 0));
    const shin = bone(`shin${s}`, thigh, [0, 0.45, 0]);
    const foot = bone(`foot${s}`, shin, [0, 0.45, 0], new Vector3(0, 0, 1));
    bone(`toe${s}`, foot, [0, 0.15, 0]);
  });
  hips.updateMatrixWorld(true);
  return hips;
}

const visible = () => new Array(33).fill(1);

describe('retarget helpers', () => {
  it('maps MediaPipe world points to scene points', () => {
    expect(toScene({ x: 1, y: 2, z: 3 }).toArray()).toEqual([1, -2, -3]);
  });

  it('rotates about an axis with Rodrigues and measures flexion', () => {
    const v = rotateAbout(new Vector3(0, -1, 0), new Vector3(1, 0, 0), Math.PI / 2);
    expect(v.x).toBeCloseTo(0, 9);
    expect(v.y).toBeCloseTo(0, 9);
    expect(v.z).toBeCloseTo(-1, 9);
    expect(segmentFlexion(new Vector3(0, -1, 0), v)).toBeCloseTo(90, 9);
  });

  it('takes the hinge from the bent limb and the fallback when straight', () => {
    const down = new Vector3(0, -1, 0);
    const back = new Vector3(0, -1, -1);
    // Bent backwards: the normal is +x (left) and agrees with the fallback.
    const bent = limbHinge(down, back, new Vector3(1, 0, 0));
    expect(bent.x).toBeCloseTo(1, 6);
    // A hyperextended knee keeps the same hinge instead of flipping the leg.
    expect(limbHinge(down, new Vector3(0, -1, 0.5), new Vector3(1, 0, 0)).x).toBeCloseTo(1, 6);
    // Straight: the fallback, made perpendicular to the limb.
    const straight = limbHinge(down, down, new Vector3(1, 0.3, 0));
    expect(straight.x).toBeCloseTo(1, 6);
    expect(straight.y).toBeCloseTo(0, 6);
  });

  it('builds a basis rotation and rejects degenerate input', () => {
    const q = basisRotation(new Vector3(0, 0, -1), new Vector3(0, 1, 0));
    expect(new Vector3(1, 0, 0).applyQuaternion(q as Quaternion).z).toBeCloseTo(-1, 9);
    expect(basisRotation(new Vector3(), new Vector3(0, 1, 0))).toBeNull();
    expect(basisRotation(new Vector3(1, 0, 0), new Vector3(2, 0, 0))).toBeNull();
  });
});

describe('synthetic pose handedness', () => {
  it('is a real body, not a mirror image: the toes point where left x up points', () => {
    const w = syntheticPose(60, 60, { timestampMs: 0 }).world ?? [];
    const p = (i: number) => toScene(w[i]);
    const left = p(Landmark.leftHip).sub(p(Landmark.rightHip));
    const up = p(Landmark.leftShoulder).add(p(Landmark.rightShoulder)).sub(p(Landmark.leftHip)).sub(p(Landmark.rightHip));
    const forward = new Vector3().crossVectors(left, up).normalize();
    const toes = p(Landmark.leftFootIndex).sub(p(Landmark.leftHeel)).normalize();
    expect(forward.dot(toes)).toBeGreaterThan(0.9);
  });
});

describe('Retargeter', () => {
  it('finds every bone it needs', () => {
    const r = new Retargeter(makeRig());
    expect(r.complete).toBe(true);
    expect(r.bone('hips')).toBeDefined();
    expect(new Retargeter(new Bone()).complete).toBe(false);
  });

  it('accepts the bone names as GLTFLoader delivers them (thighL for thigh.L)', () => {
    const r = new Retargeter(makeRig(true));
    expect(r.complete).toBe(true);
    expect(r.bone('thigh.L')?.name).toBe('thighL');
    r.apply(syntheticPose(70, 40, { timestampMs: 0 }).world ?? [], visible());
    expect(r.kneeFlexion('left')).toBeCloseTo(70, 3);
    expect(r.kneeFlexion('right')).toBeCloseTo(40, 3);
  });

  it.each([[0, 0], [60, 30], [110, 90]])('bends the knees like the camera pose (%d / %d)', (left, right) => {
    const r = new Retargeter(makeRig());
    const pose = syntheticPose(left, right, { timestampMs: 0 });
    r.apply(pose.world ?? [], visible());
    expect(r.kneeFlexion('left')).toBeCloseTo(left, 3);
    expect(r.kneeFlexion('right')).toBeCloseTo(right, 3);
    // The thigh follows the landmarks.
    const w = pose.world ?? [];
    const thigh = toScene(w[LEG.left.knee]).sub(toScene(w[LEG.left.hip])).normalize();
    expect(r.direction('thigh.L').angleTo(thigh)).toBeLessThan(1e-6);
  });

  it('bends knees and elbows as hinges: no twist between the two segments', () => {
    const r = new Retargeter(makeRig());
    r.apply(syntheticPose(90, 40, { timestampMs: 0 }).world ?? [], visible());
    const xOf = (name: string) => new Vector3(1, 0, 0).applyQuaternion(r.bone(name)?.getWorldQuaternion(new Quaternion()) ?? new Quaternion());
    (['L', 'R'] as const).forEach((s) => {
      const t = r.direction(`thigh.${s}`);
      const sh = r.direction(`shin.${s}`);
      const n = new Vector3().crossVectors(t, sh).normalize();
      // Both leg bones turn about the knee axis: their x axes stay on it.
      expect(Math.abs(xOf(`thigh.${s}`).dot(n))).toBeGreaterThan(0.999);
      expect(Math.abs(xOf(`shin.${s}`).dot(n))).toBeGreaterThan(0.999);
    });
  });

  it('turns the trunk once: the chest follows the shoulders, not twice the pelvis', () => {
    const r = new Retargeter(makeRig());
    const w = syntheticPose(100, 100, { timestampMs: 0 }).world ?? [];
    r.apply(w, visible());
    const p = (i: number) => toScene(w[i]);
    const up = p(Landmark.leftShoulder).add(p(Landmark.rightShoulder)).sub(p(Landmark.leftHip)).sub(p(Landmark.rightHip)).normalize();
    expect(r.direction('chest').angleTo(up)).toBeLessThan(1e-6);
    expect(r.direction('hips').angleTo(up)).toBeLessThan(1e-6);
  });

  it('takes the knee bend from the encoder when given, keeping the camera body', () => {
    const r = new Retargeter(makeRig());
    const pose = syntheticPose(20, 20, { timestampMs: 0 });
    r.apply(pose.world ?? [], visible(), { left: 75, right: null });
    expect(r.kneeFlexion('left')).toBeCloseTo(75, 3);
    expect(r.kneeFlexion('right')).toBeCloseTo(20, 3);
    // Negative encoder angles never bend the knee forwards.
    r.apply(pose.world ?? [], visible(), { left: -10, right: Number.NaN });
    expect(r.kneeFlexion('left')).toBeCloseTo(0, 3);
    expect(r.kneeFlexion('right')).toBeCloseTo(20, 3);
  });

  it('leaves hidden limbs in their rest pose and ignores short frames', () => {
    const r = new Retargeter(makeRig());
    const pose = syntheticPose(90, 90, { timestampMs: 0 });
    const vis = visible();
    [LEG.right.hip, LEG.right.knee, LEG.right.ankle, LEG.right.foot].forEach((i) => {
      vis[i] = 0;
    });
    r.apply(pose.world ?? [], vis);
    expect(r.kneeFlexion('left')).toBeCloseTo(90, 3);
    expect(r.kneeFlexion('right')).toBeCloseTo(0, 3);
    const before = r.direction('thigh.L');
    r.apply([]);
    expect(r.direction('thigh.L').angleTo(before)).toBeLessThan(1e-9);
    expect(Number.isFinite(r.lowestFootY())).toBe(true);
    r.resetPose();
    expect(r.kneeFlexion('left')).toBeCloseTo(0, 6);
  });
});

describe('2D figure geometry', () => {
  const frame = syntheticPose(60, 30, { timestampMs: 0, width: 640, height: 480 });

  it('rotates vectors in screen coordinates', () => {
    const v = rotate({ x: 1, y: 0 }, Math.PI / 2);
    expect(v.x).toBeCloseTo(0, 9);
    expect(v.y).toBeCloseTo(1, 9);
  });

  it('stands the body on the ground line and centres the hips', () => {
    const fit = fitBody(frame, 300, 400);
    const pts = imagePoints(frame).map((p) => applyFit(p, fit));
    const hipX = (pts[LEG.left.hip].x + pts[LEG.right.hip].x) / 2;
    expect(hipX).toBeCloseTo(150, 6);
    const lowest = Math.max(...[LEG.left.heel, LEG.left.foot, LEG.right.heel, LEG.right.foot].map((i) => pts[i].y));
    expect(lowest).toBeCloseTo(GROUND * 400, 6);
  });

  it('blends fits exponentially', () => {
    const next = { scale: 2, offsetX: 10, offsetY: 20 };
    expect(blendFit(null, next)).toBe(next);
    expect(blendFit({ scale: 1, offsetX: 0, offsetY: 0 }, next, 0.5)).toEqual({ scale: 1.5, offsetX: 5, offsetY: 10 });
  });

  it('draws an encoder shank that measures back as the encoder angle', () => {
    const hip = { x: 100, y: 100 };
    const knee = { x: 100, y: 200 };
    [-1, 1].forEach((sign) => {
      const ankle = shankAt(hip, knee, 70, 90, sign);
      expect(Math.hypot(ankle.x - knee.x, ankle.y - knee.y)).toBeCloseTo(90, 6);
      expect(flexionTowards(hip, knee, ankle)).toBeCloseTo(70, 6);
    });
    expect(flexionTowards(hip, hip, knee)).toBe(0);
  });

  it('finds the bend direction from the shank or, when straight, from the toes', () => {
    const hip = { x: 0, y: 0 };
    const knee = { x: 0, y: 100 };
    // Shank swung to screen-left: the thigh (down) turned clockwise.
    expect(bendSign(hip, knee, { x: -50, y: 150 }, { x: 0, y: 0 }, { x: 0, y: 0 })).toBe(1);
    expect(bendSign(hip, knee, { x: 50, y: 150 }, { x: 0, y: 0 }, { x: 0, y: 0 })).toBe(-1);
    // Straight leg, toes pointing right: the knee would bend to the left.
    expect(bendSign(hip, knee, { x: 0, y: 200 }, { x: 0, y: 200 }, { x: 30, y: 200 })).toBe(1);
    expect(bendSign(hip, knee, { x: 0, y: 200 }, { x: 0, y: 200 }, { x: -30, y: 200 })).toBe(-1);
  });

  it('puts the knee tag in front of the knee and inside the view', () => {
    const box = { width: 300, height: 260, top: 38, bottom: 206 };
    const tag = { w: 46, h: 22 };
    // Thigh straight down, knee bending with sign +1 (shank swings to screen-left): the tag goes right.
    const t = kneeTagAt({ x: 150, y: 50 }, { x: 150, y: 150 }, 1, 14, tag, box);
    expect(t.x).toBeCloseTo(150 + 14 + 23, 6);
    expect(t.y).toBeCloseTo(150, 6);
    expect(kneeTagAt({ x: 150, y: 50 }, { x: 150, y: 150 }, -1, 14, tag, box).x).toBeCloseTo(150 - 37, 6);
    // Near the edge it is pulled back in, never under the caption or the read-out.
    const edge = kneeTagAt({ x: 290, y: 100 }, { x: 290, y: 200 }, 1, 14, tag, box);
    expect(edge.x).toBe(300 - 23 - 2);
    expect(edge.y).toBe(206 - 11);
    expect(kneeTagAt({ x: 10, y: 10 }, { x: 10, y: 10 }, -1, 0, tag, box)).toEqual({ x: 25, y: 49 });
    // Overlapping tags are stacked; separate ones stay where they are.
    const [a, b] = separateTags({ x: 100, y: 100 }, { x: 110, y: 105 }, tag, box);
    expect(b.y - a.y).toBe(26);
    expect(a.x).toBe(b.x);
    expect(separateTags({ x: 0, y: 0 }, { x: 100, y: 0 }, tag, box)).toEqual([{ x: 0, y: 0 }, { x: 100, y: 0 }]);
  });

  it('builds the protractor arc with a tick every 10 degrees', () => {
    const p = protractor({ x: 0, y: 0 }, { x: 0, y: 100 }, 45, 30, 1);
    expect(p.arc.startsWith('M 0.0 130.0 A 30 30 0 0 1')).toBe(true);
    expect(p.ticks).toHaveLength(5);
    expect(protractor({ x: 0, y: 0 }, { x: 0, y: 100 }, 0, 30, -1).arc).toBe('');
  });
});
