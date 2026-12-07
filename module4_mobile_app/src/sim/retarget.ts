/**
 * @file retarget.ts
 * @brief Poses the rigged 3D character from MediaPipe world landmarks.
 *
 * Runs inside the 3D view page (bundled with three.js, see
 * scripts/build-web-bundles.js) and in the unit tests.
 *
 * Frames: MediaPipe world points have x to the image's right, y down and z
 * away from the camera; the scene uses x right, y up, z towards the viewer,
 * so p_scene = (x, -y, -z). The character's rest pose faces +z with its
 * left side on +x, so a person facing the camera appears facing the viewer.
 *
 * Every limb bone gets a full orientation, not just a direction, so limbs
 * never twist around their own axis. A bone is described by two world
 * vectors: its primary axis a (head -> tail, the landmark segment) and its
 * hinge axis b (the axis its joint bends about). With the same two vectors
 * taken in the bind pose (a0, b0) and B(a, b) = [a, b, a x b]:
 *
 *   q_world = B(a, b) B(a0, b0)^-1 q_bind
 *   q_local = q_parent_world^-1 q_world
 *
 * Thigh and shank share the knee hinge, upper arm and forearm the elbow
 * hinge: the normal of the plane through the three joints, n = u x l, as
 * long as the joint is bent; near straight it blends into the hinge the
 * limb would have if it had only swung from its bind pose with the pelvis
 * or chest. So a knee bends like a hinge, and an arm hanging straight keeps
 * its natural roll. The pelvis and chest use a full basis (left-right line
 * + up line) so the body turns too.
 *
 * The knee can be driven by the encoder instead of the camera: the shank is
 * the thigh direction turned by the encoder flexion about the knee hinge
 * (Rodrigues; +angle bends backwards).
 */

import { Bone, Matrix4, Object3D, PropertyBinding, Quaternion, Vector3 } from 'three';

import { Landmark, Side } from '../pose/landmarks';

export interface ScenePoint {
  x: number;
  y: number;
  z: number;
}

/** MediaPipe world point -> scene point. */
export function toScene(p: { x: number; y: number; z: number }): Vector3 {
  return new Vector3(p.x, -p.y, -p.z);
}

export interface KneeOverride {
  left: number | null;
  right: number | null;
}

const BONES = {
  hips: 'hips',
  chest: 'chest',
  neck: 'neck',
  head: 'head',
  upperArm: { left: 'upper_arm.L', right: 'upper_arm.R' },
  forearm: { left: 'forearm.L', right: 'forearm.R' },
  hand: { left: 'hand.L', right: 'hand.R' },
  thigh: { left: 'thigh.L', right: 'thigh.R' },
  shin: { left: 'shin.L', right: 'shin.R' },
  foot: { left: 'foot.L', right: 'foot.R' },
} as const;

const SIDES: Side[] = ['left', 'right'];

/**
 * Lookup key of a bone name. GLTFLoader passes node names through
 * PropertyBinding.sanitizeNodeName, which drops '.', so Blender's "thigh.L"
 * arrives as "thighL"; both spellings map to the same key.
 */
export const boneKey = (name: string): string => PropertyBinding.sanitizeNodeName(name);

/** Rotates v about the unit axis a by `angle` radians (Rodrigues' formula). */
export function rotateAbout(v: Vector3, a: Vector3, angle: number): Vector3 {
  const cos = Math.cos(angle);
  const sin = Math.sin(angle);
  const cross = new Vector3().crossVectors(a, v);
  const dot = a.dot(v);
  return v.clone().multiplyScalar(cos).add(cross.multiplyScalar(sin)).add(a.clone().multiplyScalar(dot * (1 - cos)));
}

/** Rotation taking the rest basis (x = left, y = up, z = forward) onto the target basis. */
export function basisRotation(left: Vector3, up: Vector3): Quaternion | null {
  const x = left.clone();
  if (x.lengthSq() < 1e-10) {
    return null;
  }
  x.normalize();
  const y = up.clone().sub(x.clone().multiplyScalar(up.dot(x)));
  if (y.lengthSq() < 1e-10) {
    return null;
  }
  y.normalize();
  const z = new Vector3().crossVectors(x, y);
  return new Quaternion().setFromRotationMatrix(new Matrix4().makeBasis(x, y, z));
}

/** Flexion between thigh (hip -> knee) and shank (knee -> ankle) directions, in degrees. */
export function segmentFlexion(thigh: Vector3, shank: Vector3): number {
  return (thigh.angleTo(shank) * 180) / Math.PI;
}

/** Unit component of v perpendicular to the unit vector a, or null if v is (almost) parallel to a. */
function perpendicular(v: Vector3, a: Vector3): Vector3 | null {
  const p = v.clone().sub(a.clone().multiplyScalar(v.dot(a)));
  return p.lengthSq() < 1e-10 ? null : p.normalize();
}

/** Rotation whose columns are a, b and a x b (b made perpendicular to a). */
function frame(a: Vector3, b: Vector3): Quaternion | null {
  const x = a.clone().normalize();
  const y = perpendicular(b, x);
  if (y === null) {
    return null;
  }
  const z = new Vector3().crossVectors(x, y);
  return new Quaternion().setFromRotationMatrix(new Matrix4().makeBasis(x, y, z));
}

/** Hinges are blended from the swing hinge (straight) to the plane normal (bent) between these angles. */
const HINGE_BLEND_DEG: [number, number] = [8, 25];

/**
 * Hinge axis of a two-segment limb: the normal of the plane through its
 * joints when bent, otherwise `fallback`. The normal is flipped to agree
 * with the fallback, so a hyperextended joint bends the other way about the
 * same axis instead of flipping the limb over.
 */
export function limbHinge(upper: Vector3, lower: Vector3, fallback: Vector3): Vector3 {
  const u = upper.clone().normalize();
  const n = new Vector3().crossVectors(u, lower.clone().normalize());
  const fb = perpendicular(fallback, u) ?? fallback.clone().normalize();
  const sin = n.length();
  if (sin < 1e-6) {
    return fb;
  }
  n.normalize();
  if (n.dot(fb) < 0) {
    n.negate();
  }
  const deg = (Math.asin(Math.min(1, sin)) * 180) / Math.PI;
  const [lo, hi] = HINGE_BLEND_DEG;
  const w = Math.max(0, Math.min(1, (deg - lo) / (hi - lo)));
  const blended = fb.multiplyScalar(1 - w).add(n.multiplyScalar(w));
  return perpendicular(blended, u) ?? n;
}

export class Retargeter {
  private readonly bones = new Map<string, Bone>();

  private readonly rest = new Map<string, Quaternion>();

  /** World orientation of every bone in the bind pose. */
  private readonly bind = new Map<string, Quaternion>();

  /** Direction from the bone's head to its tail, in the bone's own frame. */
  private readonly axis = new Map<string, Vector3>();

  constructor(readonly root: Object3D) {
    root.updateMatrixWorld(true);
    root.traverse((o) => {
      if ((o as Bone).isBone) {
        const key = boneKey(o.name);
        this.bones.set(key, o as Bone);
        this.rest.set(key, o.quaternion.clone());
        this.bind.set(key, o.getWorldQuaternion(new Quaternion()));
      }
    });
    // Blender exports bones along their local +y; the first child's offset
    // confirms it (and covers rigs exported another way).
    this.bones.forEach((bone, key) => {
      const child = bone.children.find((c) => (c as Bone).isBone && c.position.lengthSq() > 1e-10);
      this.axis.set(key, child === undefined ? new Vector3(0, 1, 0) : child.position.clone().normalize());
    });
  }

  /** True when the model has every bone the retargeting needs. */
  get complete(): boolean {
    const names: string[] = [BONES.hips, BONES.chest, BONES.neck, BONES.head];
    SIDES.forEach((s) => {
      names.push(BONES.upperArm[s], BONES.forearm[s], BONES.hand[s], BONES.thigh[s], BONES.shin[s], BONES.foot[s]);
    });
    return names.every((n) => this.bones.has(boneKey(n)));
  }

  bone(name: string): Bone | undefined {
    return this.bones.get(boneKey(name));
  }

  /** Puts every bone back into its rest orientation. */
  resetPose(): void {
    this.bones.forEach((b, key) => b.quaternion.copy(this.rest.get(key) as Quaternion));
    this.root.updateMatrixWorld(true);
  }

  private parentWorld(bone: Bone): Quaternion {
    const q = new Quaternion();
    if (bone.parent !== null) {
      bone.parent.updateWorldMatrix(true, false);
      bone.parent.getWorldQuaternion(q);
    }
    return q;
  }

  /** World orientation the bone would have with its rest local rotation under its current parent. */
  private restWorld(bone: Bone): Quaternion {
    return this.parentWorld(bone).multiply(this.rest.get(boneKey(bone.name)) as Quaternion);
  }

  private setWorld(bone: Bone, world: Quaternion): void {
    const parent = this.parentWorld(bone);
    bone.quaternion.copy(parent.invert().multiply(world));
    bone.updateMatrixWorld(true);
  }

  /** Bone axis (head -> tail) in the bind pose, world frame. */
  private bindAxis(name: string): Vector3 {
    const key = boneKey(name);
    return (this.axis.get(key) ?? new Vector3(0, 1, 0)).clone().applyQuaternion(this.bind.get(key) ?? new Quaternion()).normalize();
  }

  /** How far a bone has turned from its bind pose (world frame). */
  private turned(name: string): Quaternion {
    const key = boneKey(name);
    const bone = this.bones.get(key);
    if (bone === undefined) {
      return new Quaternion();
    }
    return bone.getWorldQuaternion(new Quaternion()).multiply((this.bind.get(key) as Quaternion).clone().invert());
  }

  /** Turns `name` so its +y axis points along `direction` (world). */
  aim(name: string, direction: Vector3): void {
    const bone = this.bone(name);
    if (bone === undefined || direction.lengthSq() < 1e-10) {
      return;
    }
    const world = this.restWorld(bone);
    const axis = (this.axis.get(boneKey(name)) as Vector3).clone().applyQuaternion(world).normalize();
    const swing = new Quaternion().setFromUnitVectors(axis, direction.clone().normalize());
    this.setWorld(bone, swing.multiply(world));
  }

  /**
   * Gives `name` the orientation whose axis is `direction` and whose hinge is
   * `hinge`, where `bindHinge` is the same hinge in the bind pose (world).
   */
  pose(name: string, direction: Vector3, hinge: Vector3, bindHinge: Vector3): void {
    const bone = this.bone(name);
    const from = frame(this.bindAxis(name), bindHinge);
    const to = frame(direction, hinge);
    if (bone === undefined || from === null || to === null) {
      return;
    }
    this.setWorld(bone, to.multiply(from.invert()).multiply(this.bind.get(boneKey(name)) as Quaternion));
  }

  /**
   * Turns `name` from its bind pose by the rotation that takes the rest basis
   * onto (left, up). The turn is absolute (world), so it is applied to the
   * bind orientation, not on top of the already turned parent.
   */
  orient(name: string, left: Vector3, up: Vector3): void {
    const bone = this.bone(name);
    const turn = basisRotation(left, up);
    if (bone === undefined || turn === null) {
      return;
    }
    this.setWorld(bone, turn.multiply(this.bind.get(boneKey(name)) as Quaternion));
  }

  /** Current head -> tail direction of a bone in world space. */
  direction(name: string): Vector3 {
    const bone = this.bone(name);
    const q = new Quaternion();
    bone?.getWorldQuaternion(q);
    return (this.axis.get(boneKey(name)) ?? new Vector3(0, 1, 0)).clone().applyQuaternion(q).normalize();
  }

  /** Current hinge (bone x axis mapped through the pose) of a limb bone, for checks and the knee arc. */
  hinge(name: string, bindHinge: Vector3): Vector3 {
    return bindHinge.clone().applyQuaternion(this.turned(name)).normalize();
  }

  /** Knee hinge in the bind pose: the character's left (+x), perpendicular to the thigh. */
  bindKneeHinge(side: Side): Vector3 {
    return perpendicular(new Vector3(1, 0, 0), this.bindAxis(BONES.thigh[side])) ?? new Vector3(1, 0, 0);
  }

  /** Elbow hinge in the bind pose: the forearm folds forwards (+z), so the hinge is a x z. */
  private bindElbowHinge(side: Side): Vector3 {
    const a = this.bindAxis(BONES.upperArm[side]);
    return perpendicular(new Vector3().crossVectors(a, new Vector3(0, 0, 1)), a) ?? new Vector3(-1, 0, 0);
  }

  /** Hinge a limb bone would have if it had only swung from its bind pose with `base` (pelvis or chest). */
  private swungHinge(name: string, base: string, bindHinge: Vector3, direction: Vector3): Vector3 {
    const turn = this.turned(base);
    const axis = this.bindAxis(name).applyQuaternion(turn);
    const swing = new Quaternion().setFromUnitVectors(axis, direction.clone().normalize());
    return bindHinge.clone().applyQuaternion(turn).applyQuaternion(swing);
  }

  /**
   * Poses the model from 33 world landmarks (MediaPipe frame).
   * `visibility` (optional, 33 values) skips limbs that the camera cannot see.
   * `knees` replaces the camera knee flexion with the encoder's, per leg.
   */
  apply(world: readonly ScenePoint[], visibility?: readonly number[], knees?: KneeOverride): void {
    if (world.length < 33) {
      return;
    }
    const p = (i: number) => toScene(world[i]);
    const seen = (...idx: number[]) => visibility === undefined || idx.every((i) => visibility[i] >= 0.3);
    this.resetPose();

    const lHip = p(Landmark.leftHip);
    const rHip = p(Landmark.rightHip);
    const lSh = p(Landmark.leftShoulder);
    const rSh = p(Landmark.rightShoulder);
    const midHip = lHip.clone().add(rHip).multiplyScalar(0.5);
    const midSh = lSh.clone().add(rSh).multiplyScalar(0.5);
    const pelvisLeft = lHip.clone().sub(rHip);
    const up = midSh.clone().sub(midHip);

    this.orient(BONES.hips, pelvisLeft, up);
    this.orient(BONES.chest, lSh.clone().sub(rSh), up);
    const midEar = p(Landmark.leftEar).add(p(Landmark.rightEar)).multiplyScalar(0.5);
    if (seen(Landmark.leftEar) || seen(Landmark.rightEar)) {
      this.aim(BONES.neck, midEar.clone().sub(midSh));
      this.orient(BONES.head, p(Landmark.leftEar).sub(p(Landmark.rightEar)), midEar.clone().sub(midSh));
    }

    SIDES.forEach((side) => {
      const s = side === 'left';
      this.poseArm(side, p, seen, s);
      this.poseLeg(side, p, seen, knees?.[side]);
    });
    this.root.updateMatrixWorld(true);
  }

  private poseArm(side: Side, p: (i: number) => Vector3, seen: (...i: number[]) => boolean, s: boolean): void {
    const sh = s ? Landmark.leftShoulder : Landmark.rightShoulder;
    const el = s ? Landmark.leftElbow : Landmark.rightElbow;
    const wr = s ? Landmark.leftWrist : Landmark.rightWrist;
    const ix = s ? Landmark.leftIndex : Landmark.rightIndex;
    const pk = s ? Landmark.leftPinky : Landmark.rightPinky;
    if (!seen(sh, el)) {
      return;
    }
    const upper = p(el).sub(p(sh));
    const bindHinge = this.bindElbowHinge(side);
    const fallback = this.swungHinge(BONES.upperArm[side], BONES.chest, bindHinge, upper);
    const lower = seen(el, wr) ? p(wr).sub(p(el)) : upper.clone();
    const hinge = limbHinge(upper, lower, fallback);
    this.pose(BONES.upperArm[side], upper, hinge, bindHinge);
    if (!seen(el, wr)) {
      return;
    }
    this.pose(BONES.forearm[side], lower, hinge, bindHinge);
    if (seen(wr, ix, pk)) {
      const hand = p(ix).add(p(pk)).multiplyScalar(0.5).sub(p(wr));
      this.pose(BONES.hand[side], hand, hinge, bindHinge);
    }
  }

  private poseLeg(side: Side, p: (i: number) => Vector3, seen: (...i: number[]) => boolean, override: number | null | undefined): void {
    const s = side === 'left';
    const hip = s ? Landmark.leftHip : Landmark.rightHip;
    const knee = s ? Landmark.leftKnee : Landmark.rightKnee;
    const ankle = s ? Landmark.leftAnkle : Landmark.rightAnkle;
    const foot = s ? Landmark.leftFootIndex : Landmark.rightFootIndex;
    const bindHinge = this.bindKneeHinge(side);
    const thighDir = seen(hip, knee) ? p(knee).sub(p(hip)) : this.direction(BONES.thigh[side]);
    const fallback = this.swungHinge(BONES.thigh[side], BONES.hips, bindHinge, thighDir);
    const camShank = seen(knee, ankle) ? p(ankle).sub(p(knee)) : thighDir.clone();
    const hinge = limbHinge(thighDir, camShank, fallback);
    this.pose(BONES.thigh[side], thighDir, hinge, bindHinge);
    let shank = camShank;
    if (override !== null && override !== undefined && Number.isFinite(override)) {
      shank = rotateAbout(thighDir.clone().normalize(), hinge, (Math.max(0, override) * Math.PI) / 180);
    } else if (!seen(knee, ankle)) {
      return;
    }
    this.pose(BONES.shin[side], shank, hinge, bindHinge);
    if (seen(ankle, foot)) {
      // Keep the foot's angle to the shank as the camera saw it.
      const turn = new Quaternion().setFromUnitVectors(camShank.clone().normalize(), shank.clone().normalize());
      const footDir = p(foot).sub(p(ankle)).applyQuaternion(turn);
      this.pose(BONES.foot[side], footDir, hinge, bindHinge);
    }
  }

  /** Knee flexion of the posed model (degrees), for checks and tests. */
  kneeFlexion(side: Side): number {
    return segmentFlexion(this.direction(BONES.thigh[side]), this.direction(BONES.shin[side]));
  }

  /** World position of a bone's head (its joint). */
  joint(name: string, target = new Vector3()): Vector3 {
    const b = this.bone(name);
    if (b !== undefined) {
      b.getWorldPosition(target);
    }
    return target;
  }

  /** Lowest world y of the feet, to keep the character standing on the floor. */
  lowestFootY(): number {
    let min = Number.POSITIVE_INFINITY;
    const v = new Vector3();
    SIDES.forEach((side) => {
      [BONES.foot[side], BONES.shin[side]].forEach((name) => {
        const b = this.bone(name);
        if (b !== undefined) {
          b.getWorldPosition(v);
          min = Math.min(min, v.y);
        }
      });
    });
    return min;
  }
}
