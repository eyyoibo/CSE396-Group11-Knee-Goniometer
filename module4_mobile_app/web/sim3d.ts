/**
 * @file sim3d.ts
 * @brief 3D simulation page: the rigged character follows the pose.
 *
 * Bundled by scripts/build-web-bundles.js (with three.js and the GLB model)
 * into src/generated/webBundles.ts and loaded into a WebView (phone) or an
 * iframe (web build). Running it in a web view keeps the WebGL work off the
 * app's JavaScript thread, which also parses the 50 Hz encoder stream.
 *
 * Messages from the app: {type:'pose', w[99], v[33] | null, knees:{left,right} | null}
 *                        {type:'reset'}   (default camera angle)
 * Messages to the app:   {type:'status', state:'ready' | 'error', message}
 *
 * The character's legs are tinted by skin weight: the left thigh and shank
 * blue, the right ones amber, as everywhere else in the app. A protractor
 * arc at each knee shows the bend; the floor carries a 10° scale ring.
 */

import {
  AmbientLight,
  BufferAttribute,
  BufferGeometry,
  CircleGeometry,
  Color,
  DirectionalLight,
  Group,
  HemisphereLight,
  Line,
  LineBasicMaterial,
  LineSegments,
  Mesh,
  MeshBasicMaterial,
  MeshStandardMaterial,
  PerspectiveCamera,
  Scene,
  SkinnedMesh,
  Vector3,
  WebGLRenderer,
} from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';

import modelBase64 from '../assets/models/lowpolyboy.glb';
import { Side } from '../src/pose/landmarks';
import { KneeOverride, Retargeter, ScenePoint } from '../src/sim/retarget';
import { palette } from '../src/theme/palette';

interface RNWindow extends Window {
  ReactNativeWebView?: { postMessage(data: string): void };
}

const host = window as RNWindow;

function send(message: object): void {
  const text = JSON.stringify(message);
  if (host.ReactNativeWebView !== undefined) {
    host.ReactNativeWebView.postMessage(text);
  } else if (window.parent !== window) {
    window.parent.postMessage(text, '*');
  }
}

const BODY_HEIGHT = 1.75;

const renderer = new WebGLRenderer({ antialias: true, alpha: false, powerPreference: 'low-power' });
renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
renderer.setClearColor(new Color(palette.base));
document.body.append(renderer.domElement);

const scene = new Scene();
const camera = new PerspectiveCamera(32, 1, 0.05, 50);
scene.add(new HemisphereLight(0xdfeeee, 0x0e1a1c, 1.4));
scene.add(new AmbientLight(0xffffff, 0.25));
const key = new DirectionalLight(0xffffff, 1.6);
key.position.set(2.5, 4, 3);
scene.add(key);
const rim = new DirectionalLight(new Color(palette.action), 0.6);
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
  left: new Line(new BufferGeometry(), new LineBasicMaterial({ color: new Color(palette.left) })),
  right: new Line(new BufferGeometry(), new LineBasicMaterial({ color: new Color(palette.right) })),
};
scene.add(arcs.left, arcs.right);

/** Tints vertices whose strongest bone is a leg bone (left blue, right amber). */
function tintLegs(mesh: SkinnedMesh): void {
  const geo = mesh.geometry;
  const skinIndex = geo.getAttribute('skinIndex');
  const skinWeight = geo.getAttribute('skinWeight');
  if (skinIndex === undefined || skinWeight === undefined) {
    return;
  }
  const names = mesh.skeleton.bones.map((b) => b.name);
  const base = new Color('#A9BDBA');
  const left = new Color(palette.left);
  const right = new Color(palette.right);
  const colors = new Float32Array(skinIndex.count * 3);
  for (let i = 0; i < skinIndex.count; i += 1) {
    let best = 0;
    let bestW = -1;
    for (let k = 0; k < 4; k += 1) {
      const w = skinWeight.getComponent(i, k);
      if (w > bestW) {
        bestW = w;
        best = skinIndex.getComponent(i, k);
      }
    }
    const name = names[best] ?? '';
    // GLTFLoader drops the '.' of Blender names: thigh.L arrives as thighL.
    const c = /^(thigh|shin)\.?L$/.test(name) ? left : /^(thigh|shin)\.?R$/.test(name) ? right : base;
    colors.set([c.r, c.g, c.b], i * 3);
  }
  geo.setAttribute('color', new BufferAttribute(colors, 3));
}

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
    root.traverse((o) => {
      const mesh = o as SkinnedMesh;
      if (mesh.isMesh) {
        mesh.frustumCulled = false;
        const isEye = !(mesh as SkinnedMesh).isSkinnedMesh;
        if (!isEye) {
          tintLegs(mesh);
        }
        mesh.material = new MeshStandardMaterial({
          color: isEye ? new Color('#18282B') : new Color('#FFFFFF'),
          vertexColors: !isEye,
          flatShading: true,
          roughness: 0.7,
          metalness: 0,
        });
      }
    });
    model.add(root);
    root.updateMatrixWorld(true);
    retargeter = new Retargeter(root);
    if (!retargeter.complete) {
      send({ type: 'status', state: 'error', message: 'The 3D model is missing leg or arm bones.' });
      return;
    }
    // Scale to a 1.75 m person standing on the floor.
    const box = { min: Number.POSITIVE_INFINITY, max: Number.NEGATIVE_INFINITY };
    const v = new Vector3();
    root.traverse((o) => {
      if ((o as SkinnedMesh).isMesh) {
        const pos = (o as SkinnedMesh).geometry.getAttribute('position');
        for (let i = 0; i < pos.count; i += 1) {
          v.fromBufferAttribute(pos, i).applyMatrix4(o.matrixWorld);
          box.min = Math.min(box.min, v.y);
          box.max = Math.max(box.max, v.y);
        }
      }
    });
    modelScale = BODY_HEIGHT / Math.max(1e-3, box.max - box.min);
    model.scale.setScalar(modelScale);
    model.position.y = -box.min * modelScale;
    groundOffset = model.position.y;
    restFootY = null;
    send({ type: 'status', state: 'ready', message: '' });
    requestRender();
  },
  (error) => send({ type: 'status', state: 'error', message: `The 3D model could not be loaded: ${String(error)}` }),
);

let groundOffset = 0;
let restFootY: number | null = null;

/** Exponential smoothing of the incoming landmarks; the camera already filtered the angles. */
let smoothed: ScenePoint[] | null = null;
const SMOOTH = 0.55;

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
}

function applyPose(flat: number[], visibility: number[] | null, knees: KneeOverride | null): void {
  if (retargeter === null || flat.length !== 99) {
    return;
  }
  const next: ScenePoint[] = [];
  for (let i = 0; i < 33; i += 1) {
    next.push({ x: flat[i * 3], y: flat[i * 3 + 1], z: flat[i * 3 + 2] });
  }
  if (smoothed === null) {
    smoothed = next;
  } else {
    smoothed = smoothed.map((p, i) => ({
      x: p.x + SMOOTH * (next[i].x - p.x),
      y: p.y + SMOOTH * (next[i].y - p.y),
      z: p.z + SMOOTH * (next[i].z - p.z),
    }));
  }
  retargeter.apply(smoothed, visibility ?? undefined, knees ?? undefined);
  // Keep the feet on the floor while squatting.
  model.updateMatrixWorld(true);
  const foot = retargeter.lowestFootY();
  if (restFootY === null) {
    retargeter.resetPose();
    model.updateMatrixWorld(true);
    restFootY = retargeter.lowestFootY() - model.position.y;
    retargeter.apply(smoothed, visibility ?? undefined, knees ?? undefined);
    model.updateMatrixWorld(true);
  }
  const footNow = retargeter.lowestFootY() - model.position.y;
  model.position.y = groundOffset + (restFootY - footNow);
  void foot;
  model.updateMatrixWorld(true);
  updateArc('left');
  updateArc('right');
  requestRender();
}

/* ---- camera orbit (drag to turn, double tap to reset) ---- */

const DEFAULT_VIEW = { azimuth: 0.6, elevation: 0.12, radius: 4.2 };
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
const endDrag = () => {
  drag = null;
};
renderer.domElement.addEventListener('pointerup', endDrag);
renderer.domElement.addEventListener('pointercancel', endDrag);

let pending = false;
function requestRender(): void {
  if (pending) {
    return;
  }
  pending = true;
  requestAnimationFrame(() => {
    pending = false;
    placeCamera();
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

function onHostMessage(data: unknown): void {
  let message: { type?: string; w?: number[]; v?: number[] | null; knees?: KneeOverride | null };
  try {
    message = (typeof data === 'string' ? JSON.parse(data) : data) as typeof message;
  } catch {
    return;
  }
  if (message?.type === 'pose' && Array.isArray(message.w)) {
    applyPose(message.w, Array.isArray(message.v) ? message.v : null, message.knees ?? null);
  } else if (message?.type === 'reset') {
    Object.assign(view, DEFAULT_VIEW);
    requestRender();
  }
}

window.addEventListener('message', (e) => onHostMessage(e.data));
document.addEventListener('message', (e) => onHostMessage((e as MessageEvent).data));
