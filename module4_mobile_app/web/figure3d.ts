/**
 * @file figure3d.ts
 * @brief 3D page: one or two people seen from the side or the front, as in the desktop program.
 *
 * Bundled by scripts/build-web-bundles.js; the character, its C code and the
 * shaders come from src/generated/figureAssets.ts as window.FIGURE_ASSETS (see
 * src/web/figurePage.ts). The page runs in a web view of its own, so drawing never
 * delays the app, and it draws only when something has changed.
 *
 * Messages from the app: {type: 'figures', figures: FigureMessage[]}
 * Messages to the app:   {type: 'status', state: 'ready' | 'error', message}
 *
 * Each figure is drawn on a hidden WebGL canvas and laid over the visible one,
 * which also carries the arcs and labels.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { palette, WEB_FONT } from '../src/theme/palette';
import { Character, In, Label, Out, unpackCharacter } from './figure3d/character';
import { Box, Change, FigureMessage, placeFigures, readFigures, Resolution } from './figure3d/figures';
import { Scene, Shaders } from './figure3d/scene';

declare global {
  interface Window {
    ReactNativeWebView?: { postMessage(data: string): void };
    FIGURE_ASSETS: { wasm: string; character: string; shaders: Shaders };
  }
}

const SIDE_COLOR = [palette.left, palette.right];
const LABEL_BOX = 'rgba(18, 23, 27, 0.86)';
const MAX_ZOOM = 3;
const SIDE_CHANGE_MS = 260;
const SIT_MS = 420;
const TURN_MS = 600;
const LABEL_CHANGE_MS = 180;

const clamp = (x: number, low: number, high: number) => Math.min(Math.max(x, low), high);

function send(state: 'ready' | 'error', message = ''): void {
  const text = JSON.stringify({ type: 'status', state, message });
  if (window.ReactNativeWebView !== undefined) {
    window.ReactNativeWebView.postMessage(text);
  } else {
    window.parent.postMessage(text, '*');
  }
}

/** What is remembered about a figure between two pictures. */
interface Shown {
  now: FigureMessage;
  /** Side the figure turned away from. */
  oldSide: number;
  sideChange: Change;
  sitChange: Change;
  /** The camera goes round the person. */
  turnChange: Change;
  labelChange: Change;
  upperLabel: number;
}

const page = document.createElement('canvas');
const pen = page.getContext('2d') as CanvasRenderingContext2D;
const hidden = document.createElement('canvas');
let character: Character;
let scene: Scene | null = null;
let shown: Shown[] = [];
let zoom = 1;
let pixelRatio = 1;
let waiting = false;
let askedAt = 0;
const resolution = new Resolution();

function fromBase64(text: string): Uint8Array<ArrayBuffer> {
  return Uint8Array.from(atob(text), (c) => c.charCodeAt(0));
}

/* ------------------------------------------------------------------ one figure */

interface Point { x: number; y: number }

const point = (out: Float32Array, place: number, side: number): Point => ({ x: out[place + 2 * side], y: out[place + 2 * side + 1] });

/** The knee angle: from the straight continuation of the thigh to the shank. */
function drawArc(out: Float32Array, side: number, isNear: boolean): void {
  const knee = point(out, Out.knee, side);
  const hip = point(out, Out.hip, side);
  const ankle = point(out, Out.ankle, side);
  const thigh = Math.atan2(knee.y - hip.y, knee.x - hip.x);
  const shank = Math.atan2(ankle.y - knee.y, ankle.x - knee.x);
  const sweep = Math.atan2(Math.sin(shank - thigh), Math.cos(shank - thigh));
  // The far one is a little larger, so both can be seen when the legs are together.
  const radius = clamp(0.135 * out[Out.metre], 15, 90) * (isNear ? 1 : 1.2);
  const strength = pen.globalAlpha;
  const line = (angle: number, dash: number[]) => {
    pen.setLineDash(dash);
    pen.beginPath();
    pen.moveTo(knee.x, knee.y);
    pen.lineTo(knee.x + (radius + 6) * Math.cos(angle), knee.y + (radius + 6) * Math.sin(angle));
    pen.stroke();
  };
  pen.fillStyle = SIDE_COLOR[side];
  pen.strokeStyle = SIDE_COLOR[side];
  pen.lineCap = 'round';
  pen.globalAlpha = strength * (isNear ? 0.17 : 0.09);
  pen.beginPath();
  pen.moveTo(knee.x, knee.y);
  pen.arc(knee.x, knee.y, radius, thigh, thigh + sweep, sweep < 0);
  pen.fill();
  pen.globalAlpha = strength * (isNear ? 1 : 0.8);
  pen.lineWidth = 1.2;
  line(thigh, [5, 4]);
  line(shank, []);
  pen.lineWidth = isNear ? 2 : 1.6;
  pen.beginPath();
  pen.arc(knee.x, knee.y, radius, thigh, thigh + sweep, sweep < 0);
  pen.stroke();
  pen.globalAlpha = strength;
  pen.lineWidth = 1.5;
  pen.strokeStyle = LABEL_BOX;
  pen.beginPath();
  pen.arc(knee.x, knee.y, 3.6, 0, 2 * Math.PI);
  pen.fill();
  pen.stroke();
}

function drawLabels(figure: Shown, out: Float32Array, box: Box, nearSide: number, turn: number, now: number): void {
  const size = Math.round(clamp(Math.min(0.034 * box.height, 0.062 * box.width), 12, 24));
  const height = Math.round(1.55 * size);
  const padding = 0.5 * size;
  const request = character.input;
  const { labels } = figure.now;
  pen.font = `bold ${size}px ${WEB_FONT}`;
  const width = pen.measureText('R 888°').width + 2 * padding;
  // Somebody who stands opposite has the left knee on the right.
  const onRight = turn >= 0.5 ? [1, -1] : [0, 0].fill(nearSide === 1 ? 1 : -1);
  const metre = out[Out.metre];
  [0, 1].forEach((side) => {
    const knee = point(out, Out.knee, side);
    const ankle = point(out, Out.ankle, side);
    // A shank that points forwards would be under the label: go above it.
    const level = (onRight[side] * (ankle.x - knee.x)) / Math.max(1, Math.hypot(ankle.x - knee.x, ankle.y - knee.y));
    request[Label.kneeX + side] = knee.x;
    request[Label.kneeY + side] = knee.y - clamp((level - 0.35) / 0.45, 0, 1) * (0.5 * height + 0.09 * metre + 4);
    request[Label.shown + side] = labels[side] === null ? 0 : 1;
    request[Label.towards + side] = onRight[side];
  });
  request[Label.distance] = clamp(0.135 * metre, 15, 90) * 1.2 + 14;
  request[Label.width] = width;
  request[Label.height] = height;
  request[Label.pictureWidth] = box.width;
  request[Label.pictureHeight] = box.height;
  request[Label.upper] = figure.sideChange.running(now) ? 1 - nearSide : figure.upperLabel;
  const before = request[Label.upper];
  figure.upperLabel = character.c.figure_labels();
  if (figure.upperLabel !== before) {
    figure.labelChange.begin(now);
  }
  const places = character.output.slice(0, 4);
  const strength = pen.globalAlpha * figure.labelChange.at(now);
  [1 - nearSide, nearSide].forEach((side) => {
    const value = labels[side];
    if (value === null) {
      return;
    }
    const [x, y] = [places[2 * side], places[2 * side + 1]];
    const knee = point(out, Out.knee, side);
    const end = { x: onRight[side] > 0 ? x : x + width, y: y + height / 2 };
    const reach = Math.hypot(end.x - knee.x, end.y - knee.y);
    pen.strokeStyle = SIDE_COLOR[side];
    pen.lineWidth = 1;
    pen.globalAlpha = strength * 0.55;
    const under = knee.x >= x && knee.x <= x + width && knee.y >= y && knee.y <= y + height;
    if (reach > 8 && !under) {
      pen.beginPath();
      pen.moveTo(knee.x + ((end.x - knee.x) * 5) / reach, knee.y + ((end.y - knee.y) * 5) / reach);
      pen.lineTo(end.x, end.y);
      pen.stroke();
    }
    pen.globalAlpha = strength;
    pen.fillStyle = LABEL_BOX;
    pen.beginPath();
    pen.roundRect(x, y, width, height, 5);
    pen.fill();
    pen.stroke();
    pen.fillStyle = SIDE_COLOR[side];
    pen.textBaseline = 'middle';
    pen.textAlign = 'left';
    pen.fillText(side === 0 ? 'L' : 'R', x + padding, y + height / 2 + 1);
    pen.textAlign = 'right';
    pen.fillText(`${Math.round(clamp(value, -999, 999))}°`, x + width - padding, y + height / 2 + 1);
  });
}

/** Draws a figure as seen from one side, over what is there already. */
function drawSide(figure: Shown, box: Box, nearSide: number, picture: number, overlay: number, now: number): void {
  const { now: f } = figure;
  const { input } = character;
  const part = figure.sitChange.at(now);
  const sitting = f.sitting ? part : 1 - part;
  const turned = figure.turnChange.at(now);
  const turn = f.fromFront ? turned : 1 - turned;
  input.set(f.angles, In.angles);
  input[In.sitting] = sitting;
  input[In.nearSide] = nearSide;
  input[In.turn] = turn;
  input[In.zoom] = zoom;
  input[In.width] = box.width;
  input[In.height] = box.height;
  input[In.cameraSide] = f.cameraLeg?.side ?? -1;
  input[In.cameraKnee] = f.cameraLeg?.knee ?? 0;
  character.c.figure_pose();
  const out = character.output.slice();
  const [width, height] = [box.width, box.height].map((v) => Math.max(1, Math.round(v * pixelRatio)));
  if (hidden.width !== width || hidden.height !== height) {
    hidden.width = width;
    hidden.height = height;
  }
  scene?.draw({
    nearSide, turn, stool: sitting, cameraSide: f.cameraLeg?.side ?? -1, width: box.width, height: box.height,
  });

  pen.globalAlpha = picture;
  pen.drawImage(hidden, 0, 0, box.width, box.height);
  if (overlay > 0) {
    // While the camera goes round, the labels go to their new places unseen. The knee
    // bends in the depth when it is seen from the front, so there is no arc to draw.
    pen.globalAlpha = overlay * Math.max(0, 1 - 2 * turn);
    [1 - nearSide, nearSide].forEach((side) => {
      if (turn < 0.5 && f.labels[side] !== null) {
        drawArc(out, side, side === nearSide);
      }
    });
    pen.globalAlpha = overlay * Math.abs(1 - 2 * turn);
    drawLabels(figure, out, box, nearSide, turn, now);
  }
  pen.globalAlpha = 1;
}

const TITLE_HEIGHT = 28;

function drawTexts(figure: Shown, box: Box): void {
  const { title, message } = figure.now;
  pen.textAlign = 'center';
  pen.textBaseline = 'middle';
  if (title !== '') {
    pen.font = `600 16px ${WEB_FONT}`;
    pen.fillStyle = palette.muted;
    pen.fillText(title, box.width / 2, 3 - TITLE_HEIGHT / 2);
  }
  if (message === '') {
    return;
  }
  pen.font = `14px ${WEB_FONT}`;
  // At most as wide as the figure: long texts go over several lines.
  const lines = message.split(' ').reduce<string[]>((all, word) => {
    const longer = `${all[all.length - 1]} ${word}`;
    if (all.length > 0 && pen.measureText(longer).width < box.width - 48) {
      return [...all.slice(0, -1), longer];
    }
    return [...all, word];
  }, []);
  const width = Math.max(...lines.map((text) => pen.measureText(text).width)) + 24;
  const height = 19 * lines.length + 10;
  const top = box.height - height - 8;
  pen.fillStyle = LABEL_BOX;
  pen.beginPath();
  pen.roundRect((box.width - width) / 2, top, width, height, Math.min(14, height / 2));
  pen.fill();
  pen.fillStyle = palette.text;
  lines.forEach((text, i) => pen.fillText(text, box.width / 2, top + 5 + 19 * (i + 0.5)));
}

/* -------------------------------------------------------------------- the page */

function draw(): void {
  waiting = false;
  const now = performance.now();
  resolution.add(now - askedAt);
  const [width, height] = [window.innerWidth, window.innerHeight];
  if (scene === null || width === 0 || height === 0) {
    return;
  }
  pixelRatio = resolution.ratio(window.devicePixelRatio || 1);
  const [w, h] = [Math.round(width * pixelRatio), Math.round(height * pixelRatio)];
  if (page.width !== w || page.height !== h) {
    page.width = w;
    page.height = h;
  }
  // The title has a line of its own, so that it never lies on a head.
  const band = shown.some((f) => f.now.title !== '') ? TITLE_HEIGHT : 0;
  const boxes = placeFigures(shown.length, width, height)
    .map((box) => ({ ...box, y: box.y + band, height: Math.max(1, box.height - band) }));
  shown.forEach((figure, i) => {
    const box = boxes[i];
    const change = figure.sideChange.at(now);
    pen.setTransform(pixelRatio, 0, 0, pixelRatio, box.x * pixelRatio, box.y * pixelRatio);
    pen.save();
    pen.beginPath();
    pen.rect(0, -band, box.width, box.height + band);
    pen.clip();
    if (change < 1) {
      drawSide(figure, box, figure.now.nearSide, 1, 0, now);
      drawSide(figure, box, figure.oldSide, 1 - change, Math.max(0, 1 - 2 * change), now);
      if (change > 0.5) {
        drawSide(figure, box, figure.now.nearSide, 0, 2 * change - 1, now);
      }
    } else {
      drawSide(figure, box, figure.now.nearSide, 1, 1, now);
    }
    drawTexts(figure, box);
    pen.restore();
  });
  if (shown.some((f) => f.sideChange.running(now) || f.sitChange.running(now) || f.turnChange.running(now)
    || f.labelChange.running(now))) {
    redraw();
  }
}

function redraw(): void {
  if (!waiting) {
    waiting = true;
    askedAt = performance.now();
    requestAnimationFrame(() => {
      try {
        draw();
      } catch (e) {
        scene = null;
        send('error', e instanceof Error ? e.message : String(e));
      }
    });
  }
}

function show(figures: FigureMessage[]): void {
  const now = performance.now();
  shown = figures.map((next, i) => {
    const old = shown.length === figures.length ? shown[i] : undefined;
    if (old === undefined) {
      return {
        now: next,
        oldSide: next.nearSide,
        sideChange: new Change(SIDE_CHANGE_MS),
        sitChange: new Change(SIT_MS),
        turnChange: new Change(TURN_MS),
        labelChange: new Change(LABEL_CHANGE_MS),
        upperLabel: 1 - next.nearSide,
      };
    }
    if (next.nearSide !== old.now.nearSide) {
      old.oldSide = old.now.nearSide;
      old.sideChange.begin(now);
    }
    if (next.sitting !== old.now.sitting) {
      old.sitChange.begin(now, 1 - old.sitChange.at(now)); // goes back from where it is
    }
    if (next.fromFront !== old.now.fromFront) {
      old.turnChange.begin(now, 1 - old.turnChange.at(now));
    }
    return { ...old, now: next };
  });
  redraw();
}

function onMessage(event: Event): void {
  try {
    const { data } = event as MessageEvent;
    const figures = readFigures(typeof data === 'string' ? JSON.parse(data) : data);
    if (figures !== null) {
      show(figures);
    }
  } catch {
    // Not a message of the app.
  }
}

/** Two fingers or the mouse wheel zoom to the knees, a double tap shows the whole person again. */
function listenForZoom(): void {
  const fingers = new Map<number, Point>();
  let start = { distance: 0, zoom: 1 };
  let lastTap = 0;
  const distance = () => {
    const [a, b] = [...fingers.values()];
    return Math.hypot(a.x - b.x, a.y - b.y);
  };
  const setZoom = (next: number) => {
    zoom = clamp(next, 1, MAX_ZOOM);
    redraw();
  };
  page.style.touchAction = 'pan-y'; // one finger still scrolls the screen around the page
  page.addEventListener('pointerdown', (e) => {
    fingers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    if (fingers.size === 2) {
      start = { distance: Math.max(1, distance()), zoom };
    } else if (e.timeStamp - lastTap < 300) {
      setZoom(1);
    }
    lastTap = e.timeStamp;
  });
  page.addEventListener('pointermove', (e) => {
    if (fingers.has(e.pointerId)) {
      fingers.set(e.pointerId, { x: e.clientX, y: e.clientY });
      if (fingers.size === 2) {
        setZoom((start.zoom * distance()) / start.distance);
      }
    }
  });
  ['pointerup', 'pointercancel'].forEach((name) => page.addEventListener(name, (e) => {
    fingers.delete((e as PointerEvent).pointerId);
  }));
  page.addEventListener('wheel', (e) => {
    const before = zoom;
    setZoom(zoom * 1.15 ** (-e.deltaY / 100));
    if (zoom !== before) {
      e.preventDefault(); // at the limit the screen around the page scrolls
    }
  }, { passive: false });
}

function startScene(): void {
  const gl = hidden.getContext('webgl2', { antialias: true, alpha: false, powerPreference: 'low-power' });
  if (gl === null) {
    throw new Error('The 3D figure needs WebGL 2, which this device does not offer. Use the 2D figure.');
  }
  scene = new Scene(gl, character, window.FIGURE_ASSETS.shaders, { background: palette.base, camera: palette.camera });
}

async function start(): Promise<void> {
  const { wasm, character: packed } = window.FIGURE_ASSETS;
  const unpacked = new Response(new Blob([fromBase64(packed)]).stream().pipeThrough(new DecompressionStream('deflate')));
  character = new Character(fromBase64(wasm), unpackCharacter(new Uint8Array(await unpacked.arrayBuffer())));
  startScene();
  page.style.width = '100%';
  page.style.height = '100%';
  page.setAttribute('aria-label', '3D figure');
  document.body.append(page);
  listenForZoom();
  // The system may take the graphics card away from a page in the background.
  hidden.addEventListener('webglcontextlost', (e) => {
    e.preventDefault();
    scene = null;
  });
  hidden.addEventListener('webglcontextrestored', () => {
    try {
      startScene();
      redraw();
    } catch (e) {
      send('error', e instanceof Error ? e.message : String(e));
    }
  });
  window.addEventListener('resize', redraw);
  send('ready');
  redraw();
}

window.addEventListener('message', onMessage);
document.addEventListener('message', onMessage); // React Native on Android
start().catch((e: unknown) => send('error', e instanceof Error ? e.message : String(e)));
