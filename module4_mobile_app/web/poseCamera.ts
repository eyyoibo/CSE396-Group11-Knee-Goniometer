/**
 * @file poseCamera.ts
 * @brief Camera page that runs MediaPipe Pose inside the app's web view.
 *
 * Bundled by scripts/build-web-bundles.js into src/generated/webBundles.ts
 * and loaded into a WebView (phone) or an iframe (web build).
 *
 * - Opens the phone camera with getUserMedia.
 * - Runs MediaPipe Pose Landmarker (Tasks Vision, VIDEO mode) on every new
 *   frame. The wasm runtime and the model are downloaded from the
 *   MediaPipe CDN the first time and then served from the web view cache.
 * - Draws the HUD on top of the video: the whole skeleton, the measured
 *   leg thicker, and a protractor arc with the knee angle.
 * - Posts every pose to the app as a compact message; the app computes the
 *   filtered angles, the side selection and the comparison with the encoder.
 *
 * Messages to the app:   {type:'status', state, message}
 *                        {type:'pose', t, w, h, lm[132], wl[99], ms}
 *                        {type:'nopose', t}
 * Messages from the app: {type:'config', facing, model, wasmBase, modelBase}
 *                        {type:'hud', side, knee, ankle}   (filtered values)
 *                        {type:'stop'}
 */

import { FilesetResolver, PoseLandmarker } from '@mediapipe/tasks-vision';

import { flexionAngle } from '../src/pose/kneeAngles';
import { edgeSide, LEG, POSE_CONNECTIONS, Side } from '../src/pose/landmarks';
import { palette } from '../src/theme/palette';

interface Config {
  facing: 'user' | 'environment';
  model: 'lite' | 'full';
  wasmBase: string;
  modelBase: string;
}

interface Hud {
  side: Side | null;
  knee: number;
  ankle: number;
}

type HostMessage = { type: 'config' } & Partial<Config> | ({ type: 'hud' } & Hud) | { type: 'stop' };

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

const status = (state: string, message = '') => send({ type: 'status', state, message });

const stage = document.createElement('div');
stage.id = 'stage';
const video = document.createElement('video');
video.setAttribute('playsinline', '');
video.muted = true;
video.autoplay = true;
const canvas = document.createElement('canvas');
stage.append(video, canvas);
document.body.append(stage);
const ctx = canvas.getContext('2d') as CanvasRenderingContext2D;

let config: Config | null = null;
let landmarker: PoseLandmarker | null = null;
let stream: MediaStream | null = null;
let running = false;
let generation = 0;
let hud: Hud = { side: null, knee: Number.NaN, ankle: Number.NaN };
let lastVideoTime = -1;

function describeError(e: unknown): string {
  const name = (e as { name?: string })?.name ?? '';
  if (name === 'NotAllowedError' || name === 'SecurityError') {
    return 'Camera access was refused. Allow the camera for this app in the phone settings.';
  }
  if (name === 'NotFoundError' || name === 'OverconstrainedError') {
    return 'No camera was found on this device.';
  }
  if (name === 'NotReadableError') {
    return 'The camera is in use by another app. Close it and try again.';
  }
  const text = e instanceof Error ? e.message : String(e);
  if (/fetch|network|Failed to load|NetworkError/i.test(text)) {
    return 'The pose model could not be downloaded. Connect to the internet once; it is cached afterwards.';
  }
  return text || 'The camera could not be started.';
}

async function createLandmarker(cfg: Config): Promise<PoseLandmarker> {
  const fileset = await FilesetResolver.forVisionTasks(cfg.wasmBase);
  const modelAssetPath = `${cfg.modelBase}/pose_landmarker_${cfg.model}/float16/latest/pose_landmarker_${cfg.model}.task`;
  const options = (delegate: 'GPU' | 'CPU') => ({
    baseOptions: { modelAssetPath, delegate },
    runningMode: 'VIDEO' as const,
    numPoses: 1,
    minPoseDetectionConfidence: 0.5,
    minPosePresenceConfidence: 0.5,
    minTrackingConfidence: 0.5,
  });
  try {
    return await PoseLandmarker.createFromOptions(fileset, options('GPU'));
  } catch {
    // Some web views have no usable WebGL for the GPU delegate.
    return PoseLandmarker.createFromOptions(fileset, options('CPU'));
  }
}

function stop(): void {
  running = false;
  generation += 1;
  stream?.getTracks().forEach((track) => track.stop());
  stream = null;
  video.srcObject = null;
  ctx.clearRect(0, 0, canvas.width, canvas.height);
}

async function start(cfg: Config): Promise<void> {
  stop();
  const mine = generation;
  config = cfg;
  stage.classList.toggle('mirror', cfg.facing === 'user');
  try {
    status('loading', 'Starting the camera');
    if (navigator.mediaDevices?.getUserMedia === undefined) {
      throw new Error('This web view cannot open the camera.');
    }
    const media = await navigator.mediaDevices.getUserMedia({
      audio: false,
      video: { facingMode: cfg.facing, width: { ideal: 640 }, height: { ideal: 480 }, frameRate: { ideal: 30 } },
    });
    if (mine !== generation) {
      media.getTracks().forEach((t) => t.stop());
      return;
    }
    stream = media;
    video.srcObject = media;
    await video.play();
    status('loading', 'Loading the pose model');
    if (landmarker === null || (landmarker as unknown as { __model?: string }).__model !== cfg.model) {
      landmarker?.close();
      landmarker = await createLandmarker(cfg);
      (landmarker as unknown as { __model?: string }).__model = cfg.model;
    }
    if (mine !== generation) {
      return;
    }
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;
    running = true;
    status('ready', `${video.videoWidth}×${video.videoHeight}`);
    schedule(mine);
  } catch (e) {
    if (mine === generation) {
      stop();
      status('error', describeError(e));
    }
  }
}

type FrameMeta = { captureTime?: number };

function schedule(mine: number): void {
  const v = video as HTMLVideoElement & {
    requestVideoFrameCallback?: (cb: (now: number, meta: FrameMeta) => void) => number;
  };
  if (typeof v.requestVideoFrameCallback === 'function') {
    v.requestVideoFrameCallback((_now, meta) => onFrame(mine, meta));
  } else {
    requestAnimationFrame(() => onFrame(mine, {}));
  }
}

const round = (x: number, digits = 4) => Math.round(x * 10 ** digits) / 10 ** digits;

function onFrame(mine: number, meta: FrameMeta): void {
  if (!running || mine !== generation || landmarker === null) {
    return;
  }
  if (video.currentTime !== lastVideoTime && video.readyState >= 2) {
    lastVideoTime = video.currentTime;
    // Phone clock at capture: the frame's capture time when the browser gives it.
    const perfNow = performance.now();
    const captured = meta.captureTime !== undefined && meta.captureTime > 0 && meta.captureTime <= perfNow
      ? Date.now() - (perfNow - meta.captureTime)
      : Date.now();
    if (canvas.width !== video.videoWidth || canvas.height !== video.videoHeight) {
      canvas.width = video.videoWidth;
      canvas.height = video.videoHeight;
    }
    const begin = performance.now();
    const result = landmarker.detectForVideo(video, perfNow);
    const ms = performance.now() - begin;
    const lms = result.landmarks[0];
    const wls = result.worldLandmarks?.[0];
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    if (lms !== undefined && lms.length === 33) {
      const lm: number[] = [];
      lms.forEach((p) => lm.push(round(p.x), round(p.y), round(p.z), round(p.visibility ?? 0, 3)));
      const wl: number[] = [];
      wls?.forEach((p) => wl.push(round(p.x), round(p.y), round(p.z)));
      drawHud(lms.map((p) => ({ x: p.x * canvas.width, y: p.y * canvas.height, v: p.visibility ?? 0 })));
      send({ type: 'pose', t: Math.round(captured), w: canvas.width, h: canvas.height, lm, wl, ms: round(ms, 1) });
    } else {
      send({ type: 'nopose', t: Math.round(captured) });
    }
  }
  schedule(mine);
}

interface Px {
  x: number;
  y: number;
  v: number;
}

const COLORS = { left: palette.left, right: palette.right, center: palette.text };

/** A label in a dark rounded tag (readable over any picture), kept inside the canvas. */
function drawText(text: string, x: number, y: number, color: string, size: number): void {
  ctx.save();
  ctx.font = `bold ${size}px system-ui, -apple-system, "Segoe UI", Roboto, sans-serif`;
  const w = ctx.measureText(text).width + size * 0.9;
  const h = size * 1.45;
  const cx = Math.max(w / 2 + 2, Math.min(canvas.width - w / 2 - 2, x));
  const cy = Math.max(h / 2 + 2, Math.min(canvas.height - h / 2 - 2, y));
  if (config?.facing === 'user') {
    // The stage is mirrored for the selfie camera; un-mirror the labels.
    ctx.translate(cx, cy);
    ctx.scale(-1, 1);
    ctx.translate(-cx, -cy);
  }
  ctx.fillStyle = 'rgba(18,18,18,0.85)';
  ctx.strokeStyle = color;
  ctx.lineWidth = Math.max(1.5, size / 9);
  ctx.beginPath();
  if (typeof ctx.roundRect === 'function') {
    ctx.roundRect(cx - w / 2, cy - h / 2, w, h, h / 4);
  } else {
    ctx.rect(cx - w / 2, cy - h / 2, w, h);
  }
  ctx.fill();
  ctx.stroke();
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillStyle = color;
  ctx.fillText(text, cx, cy + size * 0.04);
  ctx.restore();
}

/** Protractor arc at the knee between the thigh and shank, with 10° ticks. */
function drawProtractor(hip: Px, knee: Px, ankle: Px, angle: number, color: string, unit: number): void {
  const a0 = Math.atan2(hip.y - knee.y, hip.x - knee.x);
  const a1 = Math.atan2(ankle.y - knee.y, ankle.x - knee.x);
  // The extension of the thigh beyond the knee is the 0° line of the scale.
  const zero = a0 + Math.PI;
  let sweep = a1 - zero;
  while (sweep > Math.PI) sweep -= 2 * Math.PI;
  while (sweep < -Math.PI) sweep += 2 * Math.PI;
  const r = Math.min(Math.hypot(hip.x - knee.x, hip.y - knee.y), Math.hypot(ankle.x - knee.x, ankle.y - knee.y)) * 0.45;
  ctx.save();
  ctx.strokeStyle = color;
  ctx.globalAlpha = 0.9;
  ctx.lineWidth = unit * 1.2;
  ctx.setLineDash([unit * 2, unit * 2]);
  ctx.beginPath();
  ctx.moveTo(knee.x, knee.y);
  ctx.lineTo(knee.x + Math.cos(zero) * r * 1.25, knee.y + Math.sin(zero) * r * 1.25);
  ctx.stroke();
  ctx.setLineDash([]);
  ctx.lineWidth = unit * 2;
  ctx.beginPath();
  ctx.arc(knee.x, knee.y, r, zero, zero + sweep, sweep < 0);
  ctx.stroke();
  const steps = Math.floor(Math.abs(sweep) / (Math.PI / 18));
  for (let i = 0; i <= steps; i += 1) {
    const a = zero + Math.sign(sweep) * i * (Math.PI / 18);
    const long = i % 3 === 0;
    const r0 = r - unit * (long ? 5 : 3);
    ctx.lineWidth = unit * (long ? 1.4 : 1);
    ctx.beginPath();
    ctx.moveTo(knee.x + Math.cos(a) * r0, knee.y + Math.sin(a) * r0);
    ctx.lineTo(knee.x + Math.cos(a) * r, knee.y + Math.sin(a) * r);
    ctx.stroke();
  }
  ctx.restore();
  // In front of the knee, opposite the bend, so it never covers the leg.
  const front = zero - (sweep >= 0 ? 1 : -1) * (Math.PI / 2);
  const d = r * 0.6 + unit * 26;
  drawText(`${angle.toFixed(0)}°`, knee.x + Math.cos(front) * d, knee.y + Math.sin(front) * d, color, unit * 12);
}

function drawHud(points: Px[]): void {
  const unit = Math.max(1, canvas.height / 360);
  const visible = (p: Px) => p.v >= 0.3;
  const side = hud.side ?? (
    points[LEG.left.knee].v >= points[LEG.right.knee].v ? 'left' : 'right'
  );
  const measured = LEG[side];
  const measuredEdges = new Set([
    `${measured.hip}-${measured.knee}`, `${measured.knee}-${measured.ankle}`,
    `${measured.ankle}-${measured.foot}`, `${measured.ankle}-${measured.heel}`, `${measured.heel}-${measured.foot}`,
  ]);
  ctx.lineCap = 'round';
  POSE_CONNECTIONS.forEach(([a, b]) => {
    const pa = points[a];
    const pb = points[b];
    if (!visible(pa) || !visible(pb)) {
      return;
    }
    const strong = measuredEdges.has(`${a}-${b}`) || measuredEdges.has(`${b}-${a}`);
    ctx.strokeStyle = COLORS[edgeSide(a, b)];
    ctx.globalAlpha = strong ? 1 : 0.75;
    ctx.lineWidth = unit * (strong ? 5 : 2.5);
    ctx.beginPath();
    ctx.moveTo(pa.x, pa.y);
    ctx.lineTo(pb.x, pb.y);
    ctx.stroke();
  });
  ctx.globalAlpha = 1;
  points.forEach((p, i) => {
    if (!visible(p) || i < 11) {
      return;
    }
    ctx.fillStyle = palette.base;
    ctx.strokeStyle = COLORS[edgeSide(i, i)];
    ctx.lineWidth = unit * 1.5;
    ctx.beginPath();
    ctx.arc(p.x, p.y, unit * 3.2, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
  });
  const hip = points[measured.hip];
  const knee = points[measured.knee];
  const ankle = points[measured.ankle];
  if ([hip, knee, ankle].every((p) => p.v >= 0.6)) {
    // The app's filtered angle when it has one, otherwise this frame's raw angle.
    const angle = Number.isFinite(hud.knee) && hud.side === side ? hud.knee : flexionAngle(hip, knee, ankle);
    if (Number.isFinite(angle)) {
      drawProtractor(hip, knee, ankle, angle, palette.camera, unit);
    }
    const foot = points[measured.foot];
    if (Number.isFinite(hud.ankle) && hud.side === side && foot.v >= 0.6) {
      const sign = hud.ankle >= 0 ? '+' : '−';
      drawText(`${sign}${Math.abs(hud.ankle).toFixed(0)}°`, ankle.x, ankle.y + unit * 22, palette.camera, unit * 9);
    }
  }
}

function onHostMessage(data: unknown): void {
  let message: HostMessage;
  try {
    message = (typeof data === 'string' ? JSON.parse(data) : data) as HostMessage;
  } catch {
    return;
  }
  if (message === null || typeof message !== 'object') {
    return;
  }
  if (message.type === 'config') {
    const next: Config = {
      facing: message.facing ?? config?.facing ?? 'environment',
      model: message.model ?? config?.model ?? 'lite',
      wasmBase: message.wasmBase ?? config?.wasmBase ?? '',
      modelBase: message.modelBase ?? config?.modelBase ?? '',
    };
    start(next).catch(() => {});
  } else if (message.type === 'hud') {
    hud = { side: message.side, knee: message.knee ?? Number.NaN, ankle: message.ankle ?? Number.NaN };
  } else if (message.type === 'stop') {
    stop();
    status('stopped');
  }
}

window.addEventListener('message', (e) => onHostMessage(e.data));
// React Native's Android WebView delivers messages on document.
document.addEventListener('message', (e) => onHostMessage((e as MessageEvent).data));
document.addEventListener('visibilitychange', () => {
  if (document.hidden && running) {
    stop();
    status('stopped', 'Paused in the background');
  }
});

status('idle');
