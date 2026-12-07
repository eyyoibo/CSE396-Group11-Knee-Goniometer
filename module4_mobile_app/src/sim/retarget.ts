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
 * Each limb bone is turned by the shortest rotation that takes its rest
 * direction (head -> tail, the bone's +y axis as Blender exports it) onto the
 * landmark segment, starting from its parent's new orientation:
 *
 *   q_world = swing(R_parent R_rest y, d) * R_parent R_rest
 *   q_local = R_parent^-1 q_world
 *
 * The pelvis and chest use a full basis (left-right line + up line) so the
 * body also turns. The knee can be driven by the encoder instead of the
 * camera: the shank is the thigh direction turned by the encoder flexion
 * about the pelvis' left-right axis (Rodrigues; +angle bends backwards).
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

export class Retargeter {
  private readonly bones = new Map<string, Bone>();

  private readonly rest = new Map<string, Quaternion>();

  /** Direction from the bone's head to its tail, in the bone's own frame. */
  private readonly axis = new Map<string, Vector3>();

  constructor(readonly root: Object3D) {
    root.traverse((o) => {
      if ((o as Bone).isBone) {
        this.bones.set(boneKey(o.name), o as Bone);
        this.rest.set(boneKey(o.name), o.quaternion.clone());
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

  /** Turns `name` by the rotation that takes the rest basis onto (left, up). */
  orient(name: string, left: Vector3, up: Vector3): void {
    const bone = this.bone(name);
    const turn = basisRotation(left, up);
    if (bone === undefined || turn === null) {
      return;
    }
    this.setWorld(bone, turn.multiply(this.restWorld(bone)));
  }

  /** Current head -> tail direction of a bone in world space. */
  direction(name: string): Vector3 {
    const bone = this.bone(name);
    const q = new Quaternion();
    bone?.getWorldQuaternion(q);
    return (this.axis.get(boneKey(name)) ?? new Vector3(0, 1, 0)).clone().applyQuaternion(q).normalize();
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

    const lateral = pelvisLeft.clone().normalize();
    SIDES.forEach((side) => {
      const s = side === 'left';
      const sh = s ? Landmark.leftShoulder : Landmark.rightShoulder;
      const el = s ? Landmark.leftElbow : Landmark.rightElbow;
      const wr = s ? Landmark.leftWrist : Landmark.rightWrist;
      const ix = s ? Landmark.leftIndex : Landmark.rightIndex;
      const pk = s ? Landmark.leftPinky : Landmark.rightPinky;
      if (seen(sh, el)) {
        this.aim(BONES.upperArm[side], p(el).sub(p(sh)));
      }
      if (seen(el, wr)) {
        this.aim(BONES.forearm[side], p(wr).sub(p(el)));
      }
      if (seen(wr, ix, pk)) {
        this.aim(BONES.hand[side], p(ix).add(p(pk)).multiplyScalar(0.5).sub(p(wr)));
      }

      const hip = s ? Landmark.leftHip : Landmark.rightHip;
      const knee = s ? Landmark.leftKnee : Landmark.rightKnee;
      const ankle = s ? Landmark.leftAnkle : Landmark.rightAnkle;
      const foot = s ? Landmark.leftFootIndex : Landmark.rightFootIndex;
      const thighDir = p(knee).sub(p(hip));
      if (seen(hip, knee)) {
        this.aim(BONES.thigh[side], thighDir);
      }
      const override = knees?.[side];
      if (override !== null && override !== undefined && Number.isFinite(override) && lateral.lengthSq() > 0) {
        const t = this.direction(BONES.thigh[side]);
        this.aim(BONES.shin[side], rotateAbout(t, lateral, (Math.max(0, override) * Math.PI) / 180));
      } else if (seen(knee, ankle)) {
        this.aim(BONES.shin[side], p(ankle).sub(p(knee)));
      }
      if (seen(ankle, foot)) {
        const footDir = p(foot).sub(p(ankle));
        // Keep the foot's angle to the shank as the camera saw it.
        const camShank = p(ankle).sub(p(knee)).normalize();
        const shank = this.direction(BONES.shin[side]);
        const turn = new Quaternion().setFromUnitVectors(camShank, shank);
        this.aim(BONES.foot[side], footDir.applyQuaternion(turn));
      }
    });
    this.root.updateMatrixWorld(true);
  }

  /** Knee flexion of the posed model (degrees), for checks and tests. */
  kneeFlexion(side: Side): number {
    return segmentFlexion(this.direction(BONES.thigh[side]), this.direction(BONES.shin[side]));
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
