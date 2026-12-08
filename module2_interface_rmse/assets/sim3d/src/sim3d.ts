/**
 * @file sim3d.ts
 * @brief 3D simulation page: the rigged character follows the pose.
 *
 * Port of module4_mobile_app/web/sim3d.ts for the Module 2 desktop interface.
 * Bundled by build.js (with three.js and the GLB model) into sim3d.bundle.js and
 * shown in a QWebEngineView (figure_web_view.py), so no network is needed.
 *
 * Calls from Python (runJavaScript):
 *   window.sim3d.pose(w[99], v[33] | null, knees {left, right} | null, root [x, y, z],
 *                     camera {side, knee} | null)   (camera = the dashed camera leg)
 *   window.sim3d.reset()      default three-quarter view
 *   window.sim3d.setView(azimuthDeg, elevationDeg)
 * Status to Python: console messages "SIM3D_STATUS {json}" with state 'ready' | 'error'.
 * The motion maths (hysteresis, smoothing, hold, rest pose, root) is done in Python
 * (body_motion.py); this page only retargets the rig and draws it.
 *
 * The character is the team's low-poly rig with two corrections made when it
 * loads: the knee is moved down so the thigh is a little longer than the
 * shank (the source model has a cartoon shank 1.5 x the thigh), and the head
 * is scaled to a human 1:7.5 body. It is coloured like a person (skin,
 * shirt, trousers, shoes) and shaded smoothly.
 *
 * MediaPipe's body landmarks are marked on the character (dots joined like
 * POSE_CONNECTIONS, left side blue, right side amber, as everywhere in the
 * app), drawn over the body so they are never hidden. Each knee carries a
 * protractor arc and its angle; a soft shadow keeps the feet on the floor.
 */

import {
  AmbientLight,
  Bone,
  BufferAttribute,
  BufferGeometry,
  CanvasTexture,
  CircleGeometry,
  Color,
  CylinderGeometry,
  DirectionalLight,
  Group,
  HemisphereLight,
  Line,
  LineBasicMaterial,
  LineSegments,
  Mesh,
  MeshBasicMaterial,
  MeshStandardMaterial,
  Object3D,
  PerspectiveCamera,
  Quaternion,
  Scene,
  SkinnedMesh,
  SphereGeometry,
  Sprite,
  SpriteMaterial,
  Vector3,
  WebGLRenderer,
} from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { mergeVertices } from 'three/examples/jsm/utils/BufferGeometryUtils.js';

import modelBase64 from '../lowpolyboy.glb';
import { Side } from './landmarks';
import { boneKey, KneeOverride, Retargeter, ScenePoint } from './retarget';
import { palette } from './palette';

function send(message: object): void {
  console.log(`SIM3D_STATUS ${JSON.stringify(message)}`);
}

const BODY_HEIGHT = 1.75;

const renderer = new WebGLRenderer({ antialias: true, alpha: false, powerPreference: 'low-power' });
renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
renderer.setClearColor(new Color(palette.base));
document.body.append(renderer.domElement);

const scene = new Scene();
const camera = new PerspectiveCamera(32, 1, 0.05, 50);
scene.add(new HemisphereLight(0xf0f0f0, 0x202020, 1.3));
scene.add(new AmbientLight(0xffffff, 0.25));
const key = new DirectionalLight(0xffffff, 1.6);
key.position.set(2.5, 4, 3);
scene.add(key);
const rim = new DirectionalLight(new Color(palette.accent), 0.35);
rim.position.set(-3, 2, -2);
scene.add(rim);

/** Floor disc with a 10° scale ring, the app's protractor motif. */
function buildFloor(): Group {
  const floor = new Group();
  const disc = new Mesh(new CircleGeometry(1.1, 72), new MeshBasicMaterial({ color: new Color(palette.surface) }));
  disc.rotation.x = -Math.PI / 2;
  floor.add(disc);
  const ticks: number[] = [];
  for (let deg = 0; deg < 360; deg += 10) {
    const a = (deg * Math.PI) / 180;
    const r0 = deg % 90 === 0 ? 0.9 : deg % 30 === 0 ? 0.96 : 1.0;
    ticks.push(Math.cos(a) * r0, 0.002, Math.sin(a) * r0, Math.cos(a) * 1.08, 0.002, Math.sin(a) * 1.08);
  }
  const g = new BufferGeometry();
  g.setAttribute('position', new BufferAttribute(new Float32Array(ticks), 3));
  floor.add(new LineSegments(g, new LineBasicMaterial({ color: new Color(palette.line) })));
  return floor;
}
scene.add(buildFloor());

const model = new Group();
scene.add(model);
let retargeter: Retargeter | null = null;
let modelScale = 1;
const arcs: Record<Side, Line> = {
  left: new Line(new BufferGeometry(), new LineBasicMaterial({ color: new Color(palette.left), depthTest: false })),
  right: new Line(new BufferGeometry(), new LineBasicMaterial({ color: new Color(palette.right), depthTest: false })),
};
arcs.left.renderOrder = 14;
arcs.right.renderOrder = 14;
scene.add(arcs.left, arcs.right);

/** Clothing colours by the bone that moves a vertex most. */
const SKIN = new Color('#D7A98A');
const SHIRT = new Color('#C9D2D8');
const TROUSERS = new Color('#3B4B5C');
const SHOES = new Color('#26292C');

function clothing(bone: string): Color {
  if (/^(thigh|shin|hips)/.test(bone)) {
    return TROUSERS;
  }
  if (/^(foot|toe)/.test(bone)) {
    return SHOES;
  }
  if (/^(spine|chest|shoulder|upper_arm)/.test(bone)) {
    return SHIRT;
  }
  return SKIN;
}

/** Index of the bone with the largest skin weight of vertex i. */
function dominantBone(mesh: SkinnedMesh, i: number): string {
  const skinIndex = mesh.geometry.getAttribute('skinIndex');
  const skinWeight = mesh.geometry.getAttribute('skinWeight');
  let best = 0;
  let bestW = -1;
  for (let k = 0; k < 4; k += 1) {
    const w = skinWeight.getComponent(i, k);
    if (w > bestW) {
      bestW = w;
      best = skinIndex.getComponent(i, k);
    }
  }
  return mesh.skeleton.bones[best]?.name ?? '';
}

/** Colours the body like a dressed person (vertex colours by dominant bone). */
function dress(mesh: SkinnedMesh): void {
  const count = mesh.geometry.getAttribute('position').count;
  const colors = new Float32Array(count * 3);
  for (let i = 0; i < count; i += 1) {
    const c = clothing(dominantBone(mesh, i));
    colors.set([c.r, c.g, c.b], i * 3);
  }
  mesh.geometry.setAttribute('color', new BufferAttribute(colors, 3));
}

/** Welds the faceted low-poly surface so it can be shaded smoothly. */
function smoothSurface(mesh: Mesh): void {
  const geo = mesh.geometry.clone();
  geo.deleteAttribute('normal');
  geo.deleteAttribute('uv');
  const merged = mergeVertices(geo, 1e-4);
  merged.computeVertexNormals();
  mesh.geometry = merged;
}

/** Thigh share of the hip-to-ankle length after the correction (adult thigh : shank is about 52 : 48). */
const THIGH_SHARE = 0.52;
/** Head scale: brings the cartoon head (18 % of the height) to about 13 %. */
const HEAD_SCALE = 0.78;

const bindPos = (mesh: SkinnedMesh, i: number, out: Vector3) => out.fromBufferAttribute(mesh.geometry.getAttribute('position') as BufferAttribute, i).applyMatrix4(mesh.bindMatrix);

/**
 * Moves each knee down along the leg so the thigh takes THIGH_SHARE of the
 * hip-to-ankle length, stretching the thigh and shortening the shank part
 * of the mesh, and rebinds the skeleton. Returns false if the bones are missing.
 */
function fixLegProportions(root: Object3D, mesh: SkinnedMesh): boolean {
  const get = (n: string) => root.getObjectByName(boneKey(n)) as Bone | undefined;
  root.updateMatrixWorld(true);
  const legs = (['L', 'R'] as const).map((s) => {
    const thigh = get(`thigh.${s}`);
    const shin = get(`shin.${s}`);
    const foot = get(`foot.${s}`);
    if (thigh === undefined || shin === undefined || foot === undefined) {
      return null;
    }
    const H = thigh.getWorldPosition(new Vector3());
    const K = shin.getWorldPosition(new Vector3());
    const A = foot.getWorldPosition(new Vector3());
    const tOld = (H.y - K.y) / Math.max(1e-6, H.y - A.y);
    const K2 = K.clone().add(H.clone().lerp(A, THIGH_SHARE).sub(H.clone().lerp(A, tOld)));
    return { s, thigh, shin, foot, H, K, A, K2 };
  });
  if (legs.some((l) => l === null)) {
    return false;
  }
  const v = new Vector3();
  const pos = mesh.geometry.getAttribute('position') as BufferAttribute;
  const inv = mesh.bindMatrixInverse;
  for (let i = 0; i < pos.count; i += 1) {
    if (!/^(thigh|shin|foot|toe|hips)/.test(dominantBone(mesh, i))) {
      continue;
    }
    bindPos(mesh, i, v);
    const leg = legs[v.x >= 0 ? 0 : 1];
    if (leg === null || v.y <= leg.A.y || v.y >= leg.H.y) {
      continue;
    }
    // Axis point at this height on the old and on the new leg polyline.
    let shift: Vector3;
    if (v.y >= leg.K.y) {
      const t = (v.y - leg.K.y) / (leg.H.y - leg.K.y);
      shift = leg.K2.clone().sub(leg.K).multiplyScalar(1 - t);
      // Stretch the thigh: the same fraction of the longer segment.
      const yNew = leg.K2.y + t * (leg.H.y - leg.K2.y);
      shift.y = yNew - v.y;
    } else {
      const t = (v.y - leg.A.y) / (leg.K.y - leg.A.y);
      shift = leg.K2.clone().sub(leg.K).multiplyScalar(t);
      const yNew = leg.A.y + t * (leg.K2.y - leg.A.y);
      shift.y = yNew - v.y;
    }
    v.add(shift).applyMatrix4(inv);
    pos.setXYZ(i, v.x, v.y, v.z);
  }
  pos.needsUpdate = true;
  legs.forEach((leg) => {
    if (leg === null) {
      return;
    }
    leg.shin.position.copy(leg.thigh.worldToLocal(leg.K2.clone()));
    leg.shin.updateMatrixWorld(true);
    leg.foot.position.copy(leg.shin.worldToLocal(leg.A.clone()));
    leg.foot.updateMatrixWorld(true);
  });
  root.updateMatrixWorld(true);
  mesh.skeleton.calculateInverses();
  return true;
}

/* ---- landmarks drawn on the character ---- */

type Anchor = { bone: Bone; offset: Vector3; side: Side | 'center' };

const LANDMARK_RADIUS = 0.024;
const LINK_RADIUS = 0.008;
const sideColor = (side: Side | 'center') => new Color(side === 'left' ? palette.left : side === 'right' ? palette.right : '#F2F5F4');

const overlay = new Group();
overlay.renderOrder = 10;
scene.add(overlay);
let anchors: Record<string, Anchor> = {};
let dots: { key: string; mesh: Mesh }[] = [];
let links: { a: string; b: string; mesh: Mesh }[] = [];

/** Landmark name -> [bone, how to find the point]. Bone heads are the joints; foot points come from the mesh. */
const LANDMARK_BONES: [string, string, Side | 'center'][] = [
  ['shoulderL', 'upper_arm.L', 'left'], ['shoulderR', 'upper_arm.R', 'right'],
  ['elbowL', 'forearm.L', 'left'], ['elbowR', 'forearm.R', 'right'],
  ['wristL', 'hand.L', 'left'], ['wristR', 'hand.R', 'right'],
  ['handL', 'f_middle03.L', 'left'], ['handR', 'f_middle03.R', 'right'],
  ['hipL', 'thigh.L', 'left'], ['hipR', 'thigh.R', 'right'],
  ['kneeL', 'shin.L', 'left'], ['kneeR', 'shin.R', 'right'],
  ['ankleL', 'foot.L', 'left'], ['ankleR', 'foot.R', 'right'],
];

/** Pairs joined by a bar (the body part of MediaPipe's POSE_CONNECTIONS). */
const LANDMARK_LINKS: [string, string][] = [
  ['shoulderL', 'shoulderR'], ['hipL', 'hipR'], ['shoulderL', 'hipL'], ['shoulderR', 'hipR'],
  ['shoulderL', 'elbowL'], ['elbowL', 'wristL'], ['wristL', 'handL'],
  ['shoulderR', 'elbowR'], ['elbowR', 'wristR'], ['wristR', 'handR'],
  ['hipL', 'kneeL'], ['kneeL', 'ankleL'], ['ankleL', 'heelL'], ['heelL', 'toeL'], ['ankleL', 'toeL'],
  ['hipR', 'kneeR'], ['kneeR', 'ankleR'], ['ankleR', 'heelR'], ['heelR', 'toeR'], ['ankleR', 'toeR'],
];

function overlayMaterial(color: Color, opacity: number): MeshBasicMaterial {
  return new MeshBasicMaterial({ color, transparent: true, opacity, depthTest: false, depthWrite: false });
}

/** Finds the landmark anchors on the bind pose and builds the dots and bars. */
function buildLandmarks(root: Object3D, mesh: SkinnedMesh): void {
  const get = (n: string) => root.getObjectByName(boneKey(n)) as Bone | undefined;
  root.updateMatrixWorld(true);
  const next: Record<string, Anchor> = {};
  LANDMARK_BONES.forEach(([key, bone, side]) => {
    const b = get(bone);
    if (b !== undefined) {
      next[key] = { bone: b, offset: new Vector3(), side };
    }
  });
  // Nose: the most forward point of the head. Heel and toe: the back and front of each shoe.
  const v = new Vector3();
  const pos = mesh.geometry.getAttribute('position');
  const extreme: Record<string, { z: number; p: Vector3 }> = {};
  const keep = (key: string, z: number, better: (a: number, b: number) => boolean) => {
    if (extreme[key] === undefined || better(z, extreme[key].z)) {
      extreme[key] = { z, p: v.clone() };
    }
  };
  for (let i = 0; i < pos.count; i += 1) {
    const bone = dominantBone(mesh, i);
    bindPos(mesh, i, v);
    if (/^head/.test(bone)) {
      keep('nose', v.z, (a, b) => a > b);
    } else if (/^(foot|toe)/.test(bone)) {
      const s = v.x >= 0 ? 'L' : 'R';
      keep(`toe${s}`, v.z, (a, b) => a > b);
      keep(`heel${s}`, v.z, (a, b) => a < b);
    }
  }
  const attach = (key: string, bone: string, side: Side | 'center') => {
    const b = get(bone);
    const e = extreme[key];
    if (b !== undefined && e !== undefined) {
      next[key] = { bone: b, offset: b.worldToLocal(e.p.clone()), side };
    }
  };
  attach('nose', 'head', 'center');
  attach('toeL', 'toe.L', 'left');
  attach('toeR', 'toe.R', 'right');
  attach('heelL', 'foot.L', 'left');
  attach('heelR', 'foot.R', 'right');
  anchors = next;

  overlay.clear();
  const dotGeo = new SphereGeometry(LANDMARK_RADIUS, 16, 12);
  const ringGeo = new SphereGeometry(LANDMARK_RADIUS * 1.45, 16, 12);
  dots = Object.keys(anchors).map((key) => {
    const g = new Group();
    const ring = new Mesh(ringGeo, overlayMaterial(new Color('#0B1416'), 0.55));
    ring.renderOrder = 11;
    const dot = new Mesh(dotGeo, overlayMaterial(sideColor(anchors[key].side), 1));
    dot.renderOrder = 13;
    g.add(ring, dot);
    overlay.add(g);
    return { key, mesh: g as unknown as Mesh };
  });
  const barGeo = new CylinderGeometry(LINK_RADIUS, LINK_RADIUS, 1, 8, 1);
  links = LANDMARK_LINKS.filter(([a, b]) => anchors[a] !== undefined && anchors[b] !== undefined).map(([a, b]) => {
    const side = anchors[a].side === anchors[b].side ? anchors[a].side : 'center';
    const bar = new Mesh(barGeo, overlayMaterial(sideColor(side), 0.8));
    bar.renderOrder = 12;
    overlay.add(bar);
    return { a, b, mesh: bar };
  });
}


/** Moves the dots and bars onto the posed character. */
function updateLandmarks(): void {
  const at: Record<string, Vector3> = {};
  Object.entries(anchors).forEach(([key, a]) => {
    at[key] = a.bone.localToWorld(a.offset.clone());
  });
  dots.forEach(({ key, mesh }) => mesh.position.copy(at[key]));
  links.forEach(({ a, b, mesh }) => {
    const d = at[b].clone().sub(at[a]);
    const len = d.length();
    mesh.position.copy(at[a]).addScaledVector(d, 0.5);
    mesh.scale.set(1, Math.max(1e-4, len), 1);
    if (len > 1e-6) {
      mesh.quaternion.copy(new Quaternion().setFromUnitVectors(UP, d.normalize()));
    }
  });
}

/* ---- knee angle labels ---- */

function makeLabel(side: Side): { sprite: Sprite; canvas: HTMLCanvasElement; texture: CanvasTexture; text: string; anchor: Vector3 } {
  const canvas = document.createElement('canvas');
  canvas.width = 160;
  canvas.height = 72;
  const texture = new CanvasTexture(canvas);
  const sprite = new Sprite(new SpriteMaterial({ map: texture, depthTest: false, depthWrite: false, transparent: true }));
  sprite.scale.set(0.3, 0.135, 1);
  sprite.renderOrder = 20;
  sprite.visible = false;
  scene.add(sprite);
  void side;
  return { sprite, canvas, texture, text: '', anchor: new Vector3() };
}

const labels: Record<Side, ReturnType<typeof makeLabel>> = { left: makeLabel('left'), right: makeLabel('right') };

function drawLabel(side: Side, text: string): void {
  const l = labels[side];
  if (l.text === text) {
    return;
  }
  l.text = text;
  const ctx = l.canvas.getContext('2d');
  if (ctx === null) {
    return;
  }
  ctx.clearRect(0, 0, l.canvas.width, l.canvas.height);
  ctx.fillStyle = 'rgba(18, 18, 18, 0.82)';
  ctx.beginPath();
  if (typeof ctx.roundRect === 'function') {
    ctx.roundRect(4, 6, l.canvas.width - 8, l.canvas.height - 12, 12);
  } else {
    ctx.rect(4, 6, l.canvas.width - 8, l.canvas.height - 12);
  }
  ctx.fill();
  ctx.fillStyle = side === 'left' ? palette.left : palette.right;
  ctx.font = 'bold 40px system-ui, sans-serif';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillText(text, l.canvas.width / 2, l.canvas.height / 2 + 2);
  l.texture.needsUpdate = true;
}

/* ---- soft contact shadow ---- */

function shadowTexture(): CanvasTexture {
  const c = document.createElement('canvas');
  c.width = 128;
  c.height = 128;
  const ctx = c.getContext('2d');
  if (ctx !== null) {
    const g = ctx.createRadialGradient(64, 64, 4, 64, 64, 64);
    g.addColorStop(0, 'rgba(0,0,0,0.55)');
    g.addColorStop(1, 'rgba(0,0,0,0)');
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, 128, 128);
  }
  return new CanvasTexture(c);
}

const shadow = new Mesh(new CircleGeometry(0.42, 40), new MeshBasicMaterial({ map: shadowTexture(), transparent: true, depthWrite: false }));
shadow.rotation.x = -Math.PI / 2;
shadow.position.y = 0.004;
shadow.scale.set(1, 0.7, 1);
scene.add(shadow);

function decodeBase64(text: string): ArrayBuffer {
  const bin = atob(text);
  const bytes = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i += 1) {
    bytes[i] = bin.charCodeAt(i);
  }
  return bytes.buffer;
}

new GLTFLoader().parse(
  decodeBase64(modelBase64),
  '',
  (gltf) => {
    const root = gltf.scene;
    let body: SkinnedMesh | null = null;
    root.traverse((o) => {
      const mesh = o as SkinnedMesh;
      if (mesh.isMesh) {
        mesh.frustumCulled = false;
        const isEye = !mesh.isSkinnedMesh;
        if (!isEye) {
          body = mesh;
          dress(mesh);
        }
        mesh.material = new MeshStandardMaterial({
          color: isEye ? new Color('#1B1B1B') : new Color('#FFFFFF'),
          vertexColors: !isEye,
          roughness: isEye ? 0.3 : 0.82,
          metalness: 0,
        });
      }
    });
    model.add(root);
    root.updateMatrixWorld(true);
    if (body === null || !fixLegProportions(root, body)) {
      send({ type: 'status', state: 'error', message: 'The 3D model is missing leg or arm bones.' });
      return;
    }
    const skinned: SkinnedMesh = body;
    smoothSurface(skinned);
    retargeter = new Retargeter(root);
    if (!retargeter.complete) {
      send({ type: 'status', state: 'error', message: 'The 3D model is missing leg or arm bones.' });
      return;
    }
    // Anchors are found on the unscaled bind pose (model at the origin, scale 1).
    buildLandmarks(root, skinned);
    const head = root.getObjectByName('head');
    // Height without the part of the head that the scale below removes.
    const box = { min: Number.POSITIVE_INFINITY, max: Number.NEGATIVE_INFINITY };
    const v = new Vector3();
    const pos = skinned.geometry.getAttribute('position');
    for (let i = 0; i < pos.count; i += 1) {
      bindPos(skinned, i, v);
      box.min = Math.min(box.min, v.y);
      box.max = Math.max(box.max, v.y);
    }
    const headY = head?.getWorldPosition(new Vector3()).y ?? box.max;
    head?.scale.setScalar(HEAD_SCALE);
    const height = box.max - box.min - (box.max - headY) * (1 - HEAD_SCALE);
    modelScale = BODY_HEIGHT / Math.max(1e-3, height);
    model.scale.setScalar(modelScale);
    model.position.y = -box.min * modelScale;
    groundOffset = model.position.y;
    restFootY = null;
    model.updateMatrixWorld(true);
    updateLandmarks();
    send({ type: 'status', state: 'ready', message: '' });
    requestRender();
  },
  (error) => send({ type: 'status', state: 'error', message: `The 3D model could not be loaded: ${String(error)}` }),
);

let groundOffset = 0;
let restFootY: number | null = null;
let groundSmoothed: number | null = null;
let lastGroundMs = 0;

function updateArc(side: Side): void {
  if (retargeter === null) {
    return;
  }
  const thigh = retargeter.bone(side === 'left' ? 'thigh.L' : 'thigh.R');
  const shin = retargeter.bone(side === 'left' ? 'shin.L' : 'shin.R');
  if (thigh === undefined || shin === undefined) {
    return;
  }
  const kneePos = new Vector3();
  shin.getWorldPosition(kneePos);
  const t = retargeter.direction(side === 'left' ? 'thigh.L' : 'thigh.R');
  const s = retargeter.direction(side === 'left' ? 'shin.L' : 'shin.R');
  const axis = new Vector3().crossVectors(t, s);
  const angle = t.angleTo(s);
  const pts: number[] = [];
  if (axis.lengthSq() > 1e-8) {
    axis.normalize();
    const n = Math.max(2, Math.round((angle * 180) / Math.PI / 5));
    for (let i = 0; i <= n; i += 1) {
      const d = t.clone().applyAxisAngle(axis, (angle * i) / n).multiplyScalar(0.13);
      pts.push(kneePos.x + d.x, kneePos.y + d.y, kneePos.z + d.z);
    }
  }
  const geo = new BufferGeometry();
  geo.setAttribute('position', new BufferAttribute(new Float32Array(pts), 3));
  arcs[side].geometry.dispose();
  arcs[side].geometry = geo;
  // Angle label beside the knee, on the outside of the leg.
  const label = labels[side];
  const left = retargeter.joint('thigh.L').sub(retargeter.joint('thigh.R'));
  const outward = left.lengthSq() > 1e-10 ? left.normalize().multiplyScalar(side === 'left' ? 1 : -1) : new Vector3();
  label.anchor.copy(kneePos).addScaledVector(outward, 0.2).add(new Vector3(0, 0.05, 0));
  label.sprite.position.copy(label.anchor);
  drawLabel(side, `${Math.round((angle * 180) / Math.PI)}°`);
  label.sprite.visible = true;
}

/* ---- dashed camera leg ("ghost"): what the camera measures next to the encoder leg ---- */

/** The camera's knee flexion (degrees) of the leg facing the camera. */
interface CameraKnee {
  side: Side;
  knee: number;
}

const UP = new Vector3(0, 1, 0);
const GHOST_DASH = 0.045;
const GHOST_GAP = 0.03;
const GHOST_MAX_DASHES = 28;
const ghost = new Group();
ghost.renderOrder = 15;
ghost.visible = false;
scene.add(ghost);
const ghostDashes: Mesh[] = [];
const ghostGeometry = new CylinderGeometry(0.007, 0.007, 1, 6, 1);
for (let i = 0; i < GHOST_MAX_DASHES; i += 1) {
  const dash = new Mesh(ghostGeometry, new MeshBasicMaterial({ color: new Color(palette.camera), depthTest: false, depthWrite: false, transparent: true, opacity: 0.95 }));
  dash.renderOrder = 15;
  dash.visible = false;
  ghost.add(dash);
  ghostDashes.push(dash);
}

/** Lays dashes along the polyline a-b-c (a pool of thin bars: WebGL lines are always 1 px wide). */
function dashPolyline(points: Vector3[]): void {
  let used = 0;
  for (let s = 0; s + 1 < points.length; s += 1) {
    const from = points[s];
    const dir = points[s + 1].clone().sub(from);
    const len = dir.length();
    dir.normalize();
    for (let t = 0; t < len && used < GHOST_MAX_DASHES; t += GHOST_DASH + GHOST_GAP) {
      const l = Math.min(GHOST_DASH, len - t);
      const bar = ghostDashes[used];
      used += 1;
      bar.position.copy(from).addScaledVector(dir, t + l / 2);
      bar.scale.set(1, l, 1);
      bar.quaternion.setFromUnitVectors(UP, dir);
      bar.visible = true;
    }
  }
  for (let i = used; i < GHOST_MAX_DASHES; i += 1) {
    ghostDashes[i].visible = false;
  }
}

/** Draws the camera's knee angle as a dashed leg beside the posed leg (same hip, same thigh). */
function updateGhost(cam: CameraKnee | null): void {
  if (retargeter === null || cam === null || !Number.isFinite(cam.knee)) {
    ghost.visible = false;
    return;
  }
  const s = cam.side === 'left' ? 'L' : 'R';
  const hip = retargeter.joint(`thigh.${s}`);
  const knee = retargeter.joint(`shin.${s}`);
  const ankle = retargeter.joint(`foot.${s}`);
  const thigh = retargeter.direction(`thigh.${s}`);
  const shin = retargeter.direction(`shin.${s}`);
  const axis = new Vector3().crossVectors(thigh, shin);
  if (axis.lengthSq() < 1e-8) {
    axis.set(1, 0, 0);
  }
  axis.normalize();
  if (axis.x < 0) {
    axis.negate();
  }
  const flexion = (Math.max(0, Math.min(160, cam.knee)) * Math.PI) / 180;
  const direction = thigh.clone().applyAxisAngle(axis, flexion);
  const outward = new Vector3(cam.side === 'left' ? 1 : -1, 0, 0).multiplyScalar(0.07);
  const a = hip.clone().add(outward);
  const b = knee.clone().add(outward);
  const c = b.clone().addScaledVector(direction, knee.distanceTo(ankle));
  dashPolyline([a, b, c]);
  ghost.visible = true;
}

function applyPose(flat: number[], visibility: number[] | null, knees: KneeOverride | null,
  root: number[] | null, cameraKnee: CameraKnee | null): void {
  if (retargeter === null || flat.length !== 99) {
    return;
  }
  // Python already filtered the points (body_motion.py): use them as they come.
  const smoothed: ScenePoint[] = [];
  for (let i = 0; i < 33; i += 1) {
    smoothed.push({ x: flat[i * 3], y: flat[i * 3 + 1], z: flat[i * 3 + 2] });
  }
  retargeter.apply(smoothed, visibility ?? undefined, knees ?? undefined);
  // Keep the feet on the floor while squatting.
  model.updateMatrixWorld(true);
  if (restFootY === null) {
    retargeter.resetPose();
    model.updateMatrixWorld(true);
    restFootY = retargeter.lowestFootY() - model.position.y;
    retargeter.apply(smoothed, visibility ?? undefined, knees ?? undefined);
    model.updateMatrixWorld(true);
  }
  const footNow = retargeter.lowestFootY() - model.position.y;
  // Smooth the floor height (about 0.1 s): the lowest foot jitters by a few millimetres.
  const wantedY = groundOffset + (restFootY - footNow);
  const nowMs = performance.now();
  const dtS = Math.min(0.2, Math.max(0.001, (nowMs - lastGroundMs) / 1000));
  lastGroundMs = nowMs;
  model.position.y = groundSmoothed === null
    ? wantedY
    : groundSmoothed + (wantedY - groundSmoothed) * (1 - Math.exp(-dtS / 0.1));
  groundSmoothed = model.position.y;
  // The figure follows the person sideways in the picture (metres, +x = person's left).
  model.position.x = root !== null && root.length >= 3 ? Math.max(-1.2, Math.min(1.2, root[0])) : 0;
  model.updateMatrixWorld(true);
  updateArc('left');
  updateArc('right');
  updateGhost(cameraKnee);
  updateLandmarks();
  const feet = retargeter.joint('foot.L').add(retargeter.joint('foot.R')).multiplyScalar(0.5);
  shadow.position.set(feet.x, 0.004, feet.z);
  requestRender();
}

/* ---- camera orbit (drag to turn, double tap to reset) ---- */

// Three-quarter view (35 deg yaw, 12 deg pitch): the depth is visible at once, never frontal.
const DEFAULT_VIEW = { azimuth: (35 * Math.PI) / 180, elevation: (12 * Math.PI) / 180, radius: 4.2 };
const view = { ...DEFAULT_VIEW };
const target = new Vector3(0, 0.85, 0);

function placeCamera(): void {
  const { azimuth, elevation, radius } = view;
  camera.position.set(
    target.x + radius * Math.sin(azimuth) * Math.cos(elevation),
    target.y + radius * Math.sin(elevation),
    target.z + radius * Math.cos(azimuth) * Math.cos(elevation),
  );
  camera.lookAt(target);
}

let drag: { x: number; y: number; az: number; el: number } | null = null;
let lastTap = 0;
renderer.domElement.style.touchAction = 'none';
renderer.domElement.addEventListener('pointerdown', (e) => {
  const now = Date.now();
  if (now - lastTap < 300) {
    Object.assign(view, DEFAULT_VIEW);
    requestRender();
  }
  lastTap = now;
  drag = { x: e.clientX, y: e.clientY, az: view.azimuth, el: view.elevation };
  renderer.domElement.setPointerCapture(e.pointerId);
});
renderer.domElement.addEventListener('pointermove', (e) => {
  if (drag === null) {
    return;
  }
  view.azimuth = drag.az - (e.clientX - drag.x) * 0.01;
  view.elevation = Math.max(-0.2, Math.min(1.2, drag.el + (e.clientY - drag.y) * 0.006));
  requestRender();
});
renderer.domElement.addEventListener('wheel', (e) => {
  e.preventDefault();
  view.radius = Math.max(2.2, Math.min(9, view.radius * Math.exp(e.deltaY * 0.001)));
  requestRender();
}, { passive: false });
const endDrag = () => {
  drag = null;
};
renderer.domElement.addEventListener('pointerup', endDrag);
renderer.domElement.addEventListener('pointercancel', endDrag);

/**
 * Seen from the side both knee labels land on the same spot: when their screen positions
 * are close, the left label moves up and the right one down until they are apart.
 */
const LABEL_APART = 0.13; // world units each label moves away from the other when they collide
function separateLabels(): void {
  const l = labels.left;
  const r = labels.right;
  l.sprite.position.copy(l.anchor);
  r.sprite.position.copy(r.anchor);
  if (!l.sprite.visible || !r.sprite.visible) {
    return;
  }
  camera.updateMatrixWorld(true);
  camera.matrixWorldInverse.copy(camera.matrixWorld).invert();
  const a = l.anchor.clone().project(camera);
  const b = r.anchor.clone().project(camera);
  // Screen distance in NDC; the labels are about 0.45 wide and 0.2 high there. The push
  // fades in over the last 0.08 of vertical distance so that the labels never jump.
  const dx = Math.abs(a.x - b.x);
  const dy = Math.abs(a.y - b.y);
  const closeX = dx < 0.45 ? 1 : 0;
  const push = LABEL_APART * closeX * Math.max(0, Math.min(1, (0.2 - dy) / 0.08));
  l.sprite.position.y += push;
  r.sprite.position.y -= push;
}

let pending = false;
function requestRender(): void {
  if (pending) {
    return;
  }
  pending = true;
  requestAnimationFrame(() => {
    pending = false;
    placeCamera();
    separateLabels();
    renderer.render(scene, camera);
  });
}

function resize(): void {
  const w = window.innerWidth;
  const h = window.innerHeight;
  renderer.setSize(w, h, false);
  renderer.domElement.style.width = '100%';
  renderer.domElement.style.height = '100%';
  camera.aspect = w / Math.max(1, h);
  // Fit the whole body in portrait and landscape.
  view.radius = Math.max(3.6, 3.6 / Math.min(1, camera.aspect * 1.3));
  DEFAULT_VIEW.radius = view.radius;
  camera.updateProjectionMatrix();
  requestRender();
}
window.addEventListener('resize', resize);
resize();

interface Sim3dApi {
  pose(w: number[], v: number[] | null, knees: KneeOverride | null, root: number[] | null,
    camera: CameraKnee | null): void;
  reset(): void;
  setView(azimuthDeg: number, elevationDeg: number): void;
}

(window as unknown as { sim3d: Sim3dApi }).sim3d = {
  pose: applyPose,
  reset: () => {
    Object.assign(view, DEFAULT_VIEW);
    requestRender();
  },
  setView: (azimuthDeg, elevationDeg) => {
    view.azimuth = (azimuthDeg * Math.PI) / 180;
    view.elevation = (elevationDeg * Math.PI) / 180;
    requestRender();
  },
};
