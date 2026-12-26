/**
 * @file scene.ts
 * @brief Draws the 3D person with WebGL 2, like module2_desktop/src/view3d/scene_renderer.cpp.
 *
 * Shaders, character, pose and camera are those of the desktop program; this file
 * repeats only the calls to the graphics card and the stool.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Character, Joint, JOINTS, MUSCLES, Out, VERTEX_BYTES } from './character';

export type Shaders = Record<
'Skinning' | 'ShadowVertex' | 'ShadowFragment' | 'BodyVertex' | 'Studio' | 'ShadowLookup' | 'BodyFragment'
| 'GhostFragment' | 'WallVertex' | 'WallFragment' | 'FloorVertex' | 'FloorFragment', string>;

/** What figure_pose() has put into the output of the character is drawn. */
export interface SceneView {
  /** 0 left, 1 right. */
  nearSide: number;
  /** 0 from the side to 1 from the front. */
  turn: number;
  /** 0 standing to 1 sitting on the stool. */
  stool: number;
  /** Side of the camera's leg, -1 = none. */
  cameraSide: number;
  /** Size of the picture in the unit of the character's points. */
  width: number;
  height: number;
}

type Vec3 = [number, number, number];

/** Words in the shaders for numbers of the C code, whole ones first; see figure_shader_number(). */
export const WORDS = [
  'JOINTS', 'TENSIONS', 'FIRST_ARM', 'GIRDLE_SHAPE', 'SWELL', 'GIRDLE_IN', 'CAP_IN', 'CAP_LOW', 'CAP_HIGH',
];
const WHOLE_WORDS = 4;

const MATERIALS = 16;
const CAPSULES = 8;
const SHADOW_SIZE = 1024;
const SHADOW_REACH = 1.6; // half the side of the lit square, metres
const FAR_LEG = 0.42;
const FAR_ARM = 0.5;
const STOOL_SEGMENTS = 64;
const STOOL_HEIGHT = 0.45; // of the mesh; the seat is then moved to its height
const CUSHION = 0; // materials of the stool
const METAL = 1;

const linear = (srgb: number) => (srgb <= 0.04045 ? srgb / 12.92 : ((srgb + 0.055) / 1.055) ** 2.4);
const mixed = (a: number, b: number, part: number) => a + (b - a) * part;
const clamp = (x: number, low: number, high: number) => Math.min(Math.max(x, low), high);
const normalized = ([x, y, z]: Vec3): Vec3 => {
  const length = Math.hypot(x, y, z);
  return [x / length, y / length, z / length];
};
const cross = (a: Vec3, b: Vec3): Vec3 => [
  a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0],
];
const dot = (a: Vec3, b: Vec3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];

/** "#rrggbb" as numbers from 0 to 1. */
export const rgb = (hex: string): Vec3 => (
  [1, 3, 5].map((at) => parseInt(hex.slice(at, at + 2), 16) / 255) as Vec3
);

/** World to the map of the key light, seen from `key` at `middle`; column-major. */
export function shadowMatrix(key: Vec3, middle: Vec3): Float32Array {
  const right = normalized(cross([-key[0], -key[1], -key[2]], [0, 1, 0]));
  const up = cross(key, right);
  const eye: Vec3 = [middle[0] + 4 * key[0], middle[1] + 4 * key[1], middle[2] + 4 * key[2]];
  const near = 0.5;
  const far = 7.5;
  const s = 1 / SHADOW_REACH;
  const d = 2 / (far - near);
  return new Float32Array([
    s * right[0], s * up[0], -d * key[0], 0,
    s * right[1], s * up[1], -d * key[1], 0,
    s * right[2], s * up[2], -d * key[2], 0,
    -s * dot(right, eye), -s * dot(up, eye), d * dot(key, eye) - (far + near) / (far - near), 1,
  ]);
}

interface Mesh {
  array: WebGLVertexArrayObject;
  count: number;
}

/** A linked program with the places of its uniforms. */
class Program {
  readonly at: Record<string, WebGLUniformLocation | null> = {};

  /** `words` are replaced in the text of the shaders by their numbers. */
  constructor(
    private readonly gl: WebGL2RenderingContext, vertex: string, fragment: string, words: Record<string, string>,
  ) {
    const program = gl.createProgram();
    [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, fragment]].forEach(([type, text]) => {
      const shader = gl.createShader(type as number);
      if (shader === null) {
        throw new Error('The graphics driver has no memory for a shader.');
      }
      gl.shaderSource(shader, '#version 300 es\nprecision highp float;\nprecision highp int;\n'
        + Object.entries(words).reduce((all, [word, number]) => all.replaceAll(word, number), text as string));
      gl.compileShader(shader);
      gl.attachShader(program, shader);
      if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS) && !gl.isContextLost()) {
        throw new Error(`The graphics driver refused a shader: ${gl.getShaderInfoLog(shader)?.slice(0, 300)}`);
      }
    });
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS) && !gl.isContextLost()) {
      throw new Error(`The graphics driver refused a shader: ${gl.getProgramInfoLog(program)?.slice(0, 300)}`);
    }
    const count = gl.getProgramParameter(program, gl.ACTIVE_UNIFORMS) as number;
    for (let i = 0; i < count; i += 1) {
      const name = gl.getActiveUniform(program, i)?.name.replace('[0]', '') ?? '';
      this.at[name] = gl.getUniformLocation(program, name);
    }
    this.use = () => gl.useProgram(program);
  }

  readonly use: () => void;

  /** Sets a uniform by the number of its values; a name the driver has removed is ignored. */
  set(name: string, value: number | ArrayLike<number>, size: 1 | 2 | 3 | 4 = 1): void {
    const { gl } = this;
    const place = this.at[name] ?? null;
    if (typeof value === 'number') {
      gl.uniform1f(place, value);
    } else {
      const list = value instanceof Float32Array ? value : Float32Array.from(value);
      [gl.uniform1fv, gl.uniform2fv, gl.uniform3fv, gl.uniform4fv][size - 1].call(gl, place, list);
    }
  }

  matrix(name: string, columns: Float32Array): void {
    this.gl.uniformMatrix4fv(this.at[name] ?? null, false, columns);
  }
}

/** Radius, height, part (0 seat, 1 foot), material and whether an edge follows. */
type Outline = [radius: number, y: number, part: number, material: number, sharp: boolean];

/** A round stool: its outline is turned about the y axis. */
export function stoolMesh(r: number): { vertices: Uint8Array; indices: Uint32Array } {
  const h = STOOL_HEIGHT;
  const outline: Outline[] = [
    [0, h, 0, CUSHION, false], [r - 0.04, h, 0, CUSHION, false],
    [r - 0.018, h - 0.004, 0, CUSHION, false], [r - 0.005, h - 0.014, 0, CUSHION, false],
    [r, h - 0.03, 0, CUSHION, false], [r - 0.002, h - 0.046, 0, CUSHION, false],
    [r - 0.012, h - 0.058, 0, CUSHION, true], [r - 0.02, h - 0.058, 0, METAL, false],
    [r - 0.02, h - 0.068, 0, METAL, true], [0.03, h - 0.072, 0, METAL, true],
    [0.028, h - 0.105, 0, METAL, true], [0.02, h - 0.105, 0, METAL, true],
    [0.02, 0.06, 1, METAL, false], [0.024, 0.038, 1, METAL, false],
    [0.045, 0.027, 1, METAL, false], [r - 0.01, 0.014, 1, METAL, false],
    [r, 0.008, 1, METAL, false], [r, 0, 1, METAL, false],
  ];
  const pieces = outline.length - 1;
  const vertices = new Uint8Array(pieces * (STOOL_SEGMENTS + 1) * 2 * VERTEX_BYTES);
  const view = new DataView(vertices.buffer);
  const indices: number[] = [];
  const across = (k: number): [number, number] => {
    const x = outline[k + 1][0] - outline[k][0];
    const y = outline[k + 1][1] - outline[k][1];
    const length = Math.hypot(x, y) || 1;
    return [-y / length, x / length];
  };
  const between = (a: [number, number], b: [number, number]): [number, number] => {
    const length = Math.hypot(a[0] + b[0], a[1] + b[1]) || 1;
    return [(a[0] + b[0]) / length, (a[1] + b[1]) / length];
  };
  let n = 0;
  for (let i = 0; i < pieces; i += 1) {
    // Smooth normals inside a piece, an edge where a new one starts.
    const here = across(i);
    const joinedBefore = i > 0 && !outline[i][4] && outline[i - 1][3] === outline[i][3];
    const joinedAfter = i + 1 < pieces && !outline[i + 1][4] && outline[i + 1][3] === outline[i][3];
    const normal = [joinedBefore ? between(here, across(i - 1)) : here, joinedAfter ? between(here, across(i + 1)) : here];
    const first = n;
    for (let s = 0; s <= STOOL_SEGMENTS; s += 1) {
      const a = (2 * Math.PI * s) / STOOL_SEGMENTS;
      for (let k = 0; k < 2; k += 1) {
        const [radius, y, part] = outline[i + k];
        const [out, up] = normal[k];
        const at = n * VERTEX_BYTES;
        [radius * Math.cos(a), y, radius * Math.sin(a), out * Math.cos(a), up, out * Math.sin(a)]
          .forEach((value, f) => view.setFloat32(at + 4 * f, value, true));
        vertices[at + 24] = part;
        vertices[at + 28] = 255;
        vertices[at + 32] = outline[i][3];
        vertices[at + 33] = part === 0 && y < h - 0.05 ? 120 : 235;
        n += 1;
      }
      if (s < STOOL_SEGMENTS) {
        const q = first + 2 * s;
        indices.push(q, q + 2, q + 1, q + 1, q + 2, q + 3);
      }
    }
  }
  return { vertices, indices: Uint32Array.from(indices) };
}

const isLowerLeg = (joint: number, side: number) => (
  joint === Joint.shank + side || joint === Joint.foot + side || joint === Joint.toe + side
);

export class Scene {
  private readonly shadow: Program;
  private readonly body: Program;
  private readonly ghost: Program;
  private readonly wall: Program;
  private readonly floor: Program;
  private readonly person: Mesh;
  private readonly stool: Mesh;
  private readonly empty: WebGLVertexArrayObject;
  private readonly shadowTarget: WebGLFramebuffer;
  private readonly shadowMap: WebGLTexture;
  private readonly materials = new Float32Array(4 * MATERIALS);
  /** The triangles of each lower leg follow those of the whole body. */
  private readonly legs: { first: number; count: number }[] = [];
  private readonly background: Vec3;
  private readonly cameraColor: Vec3;
  private key: Vec3 = [0, 1, 0];
  private shadowView: Float32Array = new Float32Array(16);

  constructor(
    private readonly gl: WebGL2RenderingContext,
    private readonly character: Character,
    s: Shaders,
    colors: { background: string; camera: string },
  ) {
    this.background = rgb(colors.background);
    this.cameraColor = rgb(colors.camera);
    const words = {
      ...Object.fromEntries(WORDS.map((word, i) => (
        [word, character.c.figure_shader_number(i).toFixed(i < WHOLE_WORDS ? 0 : 4)]
      ))),
      MATERIALS: String(MATERIALS),
      CAPSULES: String(CAPSULES),
    };
    const program = (vertex: string, fragment: string) => new Program(gl, vertex, fragment, words);
    this.shadow = program(s.Skinning + s.ShadowVertex, s.ShadowFragment);
    this.body = program(s.Skinning + s.BodyVertex, s.Studio + s.ShadowLookup + s.BodyFragment);
    this.ghost = program(s.Skinning + s.BodyVertex, s.GhostFragment);
    this.wall = program(s.WallVertex, s.Studio + s.WallFragment);
    this.floor = program(s.FloorVertex, s.Studio + s.ShadowLookup + s.FloorFragment);

    for (let i = 0; i < MATERIALS && character.c.figure_material(i, 0) >= 0; i += 1) {
      const channel = (k: number) => character.c.figure_material(i, k);
      this.materials.set([linear(channel(0)), linear(channel(1)), linear(channel(2)), channel(3)], 4 * i);
    }
    const { vertices, indices } = character;
    const all = Array.from({ length: 2 }, (_, side) => {
      const own: number[] = [];
      for (let i = 0; i < indices.length; i += 3) {
        const belongs = [0, 1, 2].some((k) => [0, 1, 2, 3].some((w) => {
          const at = VERTEX_BYTES * indices[i + k];
          return vertices[at + 28 + w] > 0 && isLowerLeg(vertices[at + 24 + w], side);
        }));
        if (belongs) {
          own.push(indices[i], indices[i + 1], indices[i + 2]);
        }
      }
      return own;
    });
    const together = new Uint32Array(indices.length + all[0].length + all[1].length);
    together.set(indices);
    together.set(all[0], indices.length);
    together.set(all[1], indices.length + all[0].length);
    this.legs = [
      { first: indices.length, count: all[0].length },
      { first: indices.length + all[0].length, count: all[1].length },
    ];
    this.person = { ...this.upload(vertices, together), count: indices.length };
    const stool = stoolMesh(character.c.figure_stool_radius());
    this.stool = this.upload(stool.vertices, stool.indices);
    this.empty = gl.createVertexArray();

    this.shadowMap = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, this.shadowMap);
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.DEPTH_COMPONENT24, SHADOW_SIZE, SHADOW_SIZE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_MODE, gl.COMPARE_REF_TO_TEXTURE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_FUNC, gl.LEQUAL);
    this.shadowTarget = gl.createFramebuffer();
    gl.bindFramebuffer(gl.FRAMEBUFFER, this.shadowTarget);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, this.shadowMap, 0);
    gl.drawBuffers([gl.NONE]);
    gl.readBuffer(gl.NONE);
    const complete = gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE;
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    if (!complete && !gl.isContextLost()) {
      throw new Error('The graphics driver does not support shadow maps.');
    }
  }

  private upload(vertices: Uint8Array, indices: Uint32Array): Mesh {
    const { gl } = this;
    const array = gl.createVertexArray();
    gl.bindVertexArray(array);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, vertices, gl.STATIC_DRAW);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, indices, gl.STATIC_DRAW);
    for (let i = 0; i < 5; i += 1) {
      gl.enableVertexAttribArray(i);
    }
    gl.vertexAttribPointer(0, 3, gl.FLOAT, false, VERTEX_BYTES, 0);
    gl.vertexAttribPointer(1, 3, gl.FLOAT, false, VERTEX_BYTES, 12);
    gl.vertexAttribIPointer(2, 4, gl.UNSIGNED_BYTE, VERTEX_BYTES, 24);
    gl.vertexAttribPointer(3, 4, gl.UNSIGNED_BYTE, true, VERTEX_BYTES, 28);
    gl.vertexAttribIPointer(4, 4, gl.UNSIGNED_BYTE, VERTEX_BYTES, 32); // material, occlusion, muscle, swell
    gl.bindVertexArray(null);
    return { array, count: indices.length };
  }

  private drawMesh(mesh: Mesh, first = 0, count = mesh.count): void {
    const { gl } = this;
    gl.bindVertexArray(mesh.array);
    gl.drawElements(gl.TRIANGLES, count, gl.UNSIGNED_INT, 4 * first);
  }

  private stoolSkin(height: number): Float32Array {
    const skin = new Float32Array(4 * JOINTS);
    for (let j = 0; j < JOINTS; j += 1) {
      skin[4 * j] = 1;
    }
    skin[2] = height - STOOL_HEIGHT;
    return skin;
  }

  /** The uniforms of every program that shows the wall or the key light. */
  private studio(program: Program, view: SceneView, out: Float32Array): void {
    const { width: w, height: h } = this.gl.canvas;
    const ratio = h / view.height;
    const metre = out[Out.glow + 2] * ratio;
    program.use();
    program.set('u_size', [w, h], 2);
    program.set('u_background', this.background, 3);
    // Behind the person, but near the middle also when zoomed in, and never cut off.
    program.set('u_glow', [
      clamp(out[Out.glow] * ratio, 0.4 * w, 0.6 * w), clamp(h - out[Out.glow + 1] * ratio, 0.4 * h, 0.6 * h),
      Math.min(1.2 * metre, 0.52 * w), Math.min(1.35 * metre, 0.6 * h),
    ], 4);
    program.set('u_key_direction', this.key, 3);
    program.matrix('u_shadow_view', this.shadowView);
    program.matrix('u_view', out.slice(Out.view, Out.view + 16));
  }

  private drawFloor(view: SceneView, out: Float32Array): void {
    const { gl } = this;
    const from: number[] = [];
    const to: number[] = [];
    const strength: number[] = [];
    const add = (a: Vec3, b: Vec3, radius: number, amount: number) => {
      from.push(...a, radius);
      to.push(...b);
      strength.push(amount);
    };
    const at = (joint: number) => Array.from(out.slice(Out.joints + 3 * joint, Out.joints + 3 * joint + 3)) as Vec3;
    for (let side = 0; side < 2; side += 1) {
      // The foot: from the heel to the toes, just above the sole.
      const c = Math.cos(out[Out.footTurn + side]);
      const s = Math.sin(out[Out.footTurn + side]);
      const ankle = at(Joint.foot + side);
      const down = 0.045 - this.character.c.figure_ankle_height(side);
      const sole = (z: number): Vec3 => [ankle[0], ankle[1] + c * down - s * z, ankle[2] + s * down + c * z];
      add(sole(-0.03), sole(0.15), 0.046, 1);
      add(ankle, at(Joint.shank + side), 0.055, 0.8);
      add(at(Joint.shank + side), at(Joint.thigh + side), 0.08, 0.8);
    }
    add(at(Joint.pelvis), at(Joint.chest), 0.15, 0.8);
    add([0, 0.02, -0.1], [0, 0.02, 0.1], 0.1, view.stool);

    this.studio(this.floor, view, out);
    this.floor.set('u_middle', 0.05 + 0.2 * view.stool);
    // The light ends at the edges of the picture, which lie along z or, from the front, x.
    const half = (0.5 * view.width) / out[Out.floorMetre];
    this.floor.set('u_reach', [
      mixed(1.55, Math.min(1.55, half), view.turn), mixed(Math.min(1.45, half), 1.45, view.turn),
    ], 2);
    this.floor.set('u_from', from, 4);
    this.floor.set('u_to', to, 3);
    this.floor.set('u_strength', strength);
    gl.bindVertexArray(this.empty);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }

  /** Draws what the character's output holds over the whole canvas. */
  draw(view: SceneView): void {
    const { gl } = this;
    const out = this.character.output.slice();
    const skin = out.subarray(Out.skin, Out.skin + 4 * JOINTS);
    const tension = out.subarray(Out.tension, Out.tension + 2 * MUSCLES); // the stool has no muscles
    const stoolSkin = this.stoolSkin(out[Out.stool]);
    // The light turns with the camera, so both sides of the person look the same.
    const from = view.nearSide === 0 ? 1 : -1;
    this.key = normalized([0.42 * from, 0.62, 0.66]);
    this.shadowView = shadowMatrix(this.key, [0, 0.85, 0.25 * view.stool]);

    gl.disable(gl.BLEND);
    gl.enable(gl.DEPTH_TEST);
    gl.depthFunc(gl.LEQUAL);
    gl.enable(gl.CULL_FACE);
    gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ZERO, gl.ONE);
    gl.bindTexture(gl.TEXTURE_2D, null);

    gl.bindFramebuffer(gl.FRAMEBUFFER, this.shadowTarget);
    gl.viewport(0, 0, SHADOW_SIZE, SHADOW_SIZE);
    gl.clear(gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.POLYGON_OFFSET_FILL);
    gl.polygonOffset(2, 4);
    this.shadow.use();
    this.shadow.matrix('u_view', this.shadowView);
    this.shadow.set('u_skin', skin, 4);
    this.shadow.set('u_tension', tension);
    this.drawMesh(this.person);
    if (view.stool > 0.5) {
      this.shadow.set('u_skin', stoolSkin, 4);
      this.drawMesh(this.stool);
    }
    gl.disable(gl.POLYGON_OFFSET_FILL);

    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.viewport(0, 0, gl.canvas.width, gl.canvas.height);
    gl.clearColor(...this.background, 1);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.bindTexture(gl.TEXTURE_2D, this.shadowMap);
    gl.disable(gl.DEPTH_TEST);
    gl.disable(gl.CULL_FACE);
    this.studio(this.wall, view, out);
    gl.bindVertexArray(this.empty);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    this.drawFloor(view, out); // everything else is above it
    gl.enable(gl.CULL_FACE);
    gl.enable(gl.DEPTH_TEST);

    const farSide = 1 - view.nearSide;
    // From the front no leg is the far one.
    const brightness = new Float32Array(JOINTS).fill(1);
    [Joint.thigh, Joint.shank, Joint.foot, Joint.toe].forEach((j) => { brightness[j + farSide] = mixed(FAR_LEG, 1, view.turn); });
    [Joint.upperArm, Joint.forearm, Joint.hand].forEach((j) => { brightness[j + farSide] = mixed(FAR_ARM, 1, view.turn); });
    this.studio(this.body, view, out);
    this.body.set('u_skin', skin, 4);
    this.body.set('u_tension', tension);
    this.body.set('u_eye', out.subarray(Out.eye, Out.eye + 3), 3);
    // It brightens what the key light leaves dark, so it moves to its other side.
    const fill: Vec3 = [from * (0.75 - 1.65 * view.turn), 0.12, -0.65 + 0.95 * view.turn];
    this.body.set('u_fill_direction', normalized(fill), 3);
    this.body.set('u_rim_direction', normalized([-0.62 * from, 0.62, -0.48]), 3);
    this.body.set('u_alpha', 1);
    this.body.set('u_joint_value', brightness);
    this.body.set('u_material', this.materials, 4);
    this.drawMesh(this.person);

    if (view.stool > 0) {
      const materials = new Float32Array(4 * MATERIALS);
      materials.set([0.030, 0.040, 0.050, 0.55], 4 * CUSHION);
      materials.set([0.17, 0.18, 0.20, 0.36], 4 * METAL);
      this.body.set('u_skin', stoolSkin, 4);
      this.body.set('u_material', materials, 4);
      this.body.set('u_joint_value', new Float32Array(JOINTS).fill(1));
      this.body.set('u_alpha', view.stool);
      if (view.stool < 1) {
        gl.enable(gl.BLEND);
      }
      this.drawMesh(this.stool);
      gl.disable(gl.BLEND);
    }
    if (view.cameraSide >= 0) {
      this.drawCameraLeg(view.cameraSide, out);
    }
  }

  private drawCameraLeg(side: number, out: Float32Array): void {
    const { gl, ghost } = this;
    const belongs = new Float32Array(JOINTS);
    [Joint.shank, Joint.foot, Joint.toe].forEach((j) => { belongs[j + side] = 1; });
    ghost.use();
    ghost.matrix('u_view', out.slice(Out.view, Out.view + 16));
    ghost.set('u_skin', out.subarray(Out.cameraSkin, Out.cameraSkin + 4 * JOINTS), 4);
    ghost.set('u_tension', out.subarray(Out.tension, Out.tension + 2 * MUSCLES));
    ghost.set('u_eye', out.subarray(Out.eye, Out.eye + 3), 3);
    ghost.set('u_color', this.cameraColor, 3);
    ghost.set('u_joint_value', belongs);
    // In front of everything: first only its depth, then only its nearest surface.
    const { first, count } = this.legs[side];
    gl.clear(gl.DEPTH_BUFFER_BIT);
    gl.colorMask(false, false, false, false);
    this.drawMesh(this.person, first, count);
    gl.colorMask(true, true, true, true);
    gl.enable(gl.BLEND);
    this.drawMesh(this.person, first, count);
    gl.disable(gl.BLEND);
  }
}
