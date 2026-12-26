/**
 * @file character.ts
 * @brief The character and its C code (web/figure3d/figure3d.c) in the page.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

export const JOINTS = 19;
export const VERTEX_BYTES = 36;
/** With the turn of the shoulder blade, which is no muscle but moves the skin too. */
export const MUSCLES = 8;

/** Places of the joints in kg_joint order; the right one follows the left one. */
export const Joint = { pelvis: 0, chest: 2, thigh: 5, shank: 7, foot: 9, toe: 11, upperArm: 13, forearm: 15, hand: 17 } as const;

/** Input of figure_pose() and figure_labels(), see the enums in figure3d.c. */
export const In = {
  angles: 0, sitting: 14, nearSide: 15, turn: 16, zoom: 17, width: 18, height: 19, cameraSide: 20, cameraKnee: 21,
  values: 22,
} as const;
export const Label = {
  kneeX: 0, kneeY: 2, shown: 4, towards: 6, distance: 8, width: 9, height: 10, pictureWidth: 11, pictureHeight: 12,
  upper: 13,
} as const;
export const Out = {
  view: 0, eye: 16, skin: 19, cameraSkin: 95, joints: 171, footTurn: 228, stool: 230, glow: 231, floorMetre: 234, hip: 235,
  knee: 239, ankle: 243, metre: 247, tension: 248, values: 248 + 2 * MUSCLES,
} as const;

const HEADER = 24;
const POSITION_STEPS = 20000;
const NORMAL_STEPS = 127;

/** Undoes scripts/character-pack.js (after inflating): the bytes of a character file. */
export function unpackCharacter(packed: Uint8Array): Uint8Array {
  const start = new DataView(packed.buffer, packed.byteOffset);
  const [materials, joints, vertices, indices] = [8, 12, 16, 20].map((at) => start.getUint32(at, true));
  const first = HEADER + 32 * materials + 40 * joints;
  const file = new Uint8Array(first + VERTEX_BYTES * vertices + 4 * indices);
  const view = new DataView(file.buffer);
  let at = first;
  const planes = (count: number, bytes: number, put: (i: number, value: number) => void) => {
    let value = 0;
    for (let i = 0; i < count; i += 1) {
      let folded = 0;
      for (let b = 0; b < bytes; b += 1) {
        folded |= packed[at + b * count + i] << (8 * b);
      }
      value += folded & 1 ? -(folded + 1) / 2 : folded / 2;
      put(i, value);
    }
    at += count * bytes;
  };

  file.set(packed.subarray(0, first));
  for (let k = 0; k < 3; k += 1) {
    planes(vertices, 3, (i, v) => view.setFloat32(first + VERTEX_BYTES * i + 4 * k, v / POSITION_STEPS, true));
  }
  for (let k = 3; k < 6; k += 1) {
    planes(vertices, 2, (i, v) => view.setFloat32(first + VERTEX_BYTES * i + 4 * k, v / NORMAL_STEPS, true));
  }
  for (let i = 0; i < vertices; i += 1) {
    // Rounding changed the length of the normal a little.
    const n = first + VERTEX_BYTES * i + 12;
    const [x, y, z] = [0, 4, 8].map((o) => view.getFloat32(n + o, true));
    const length = Math.hypot(x, y, z) || 1;
    view.setFloat32(n, x / length, true);
    view.setFloat32(n + 4, y / length, true);
    view.setFloat32(n + 8, z / length, true);
  }
  for (let byte = 24; byte < VERTEX_BYTES; byte += 1) {
    for (let i = 0; i < vertices; i += 1) {
      file[first + VERTEX_BYTES * i + byte] = packed[at + i];
    }
    at += vertices;
  }
  planes(indices, 3, (i, v) => view.setUint32(first + VERTEX_BYTES * vertices + 4 * i, v, true));
  return file;
}

interface Exports {
  memory: WebAssembly.Memory;
  _initialize(): void;
  figure_allocate(size: number): number;
  figure_load(data: number, size: number): number;
  figure_error(): number;
  figure_input(): number;
  figure_output(): number;
  figure_vertex_count(): number;
  figure_index_count(): number;
  figure_vertices(): number;
  figure_indices(): number;
  figure_material(material: number, channel: number): number;
  figure_ankle_height(side: number): number;
  figure_stool_radius(): number;
  figure_shader_number(number: number): number;
  figure_muscle_count(): number;
  figure_pose(): void;
  figure_labels(): number;
}

/** The C code with a character; throws with the reason if the file is refused. */
export class Character {
  readonly c: Exports;

  constructor(wasm: Uint8Array<ArrayBuffer>, file: Uint8Array) {
    const none = () => 0; // it writes no files
    this.c = new WebAssembly.Instance(new WebAssembly.Module(wasm), {
      wasi_snapshot_preview1: { fd_close: none, fd_seek: none, fd_write: none },
    }).exports as unknown as Exports;
    const { c } = this;
    c._initialize();
    if (c.figure_muscle_count() !== MUSCLES) {
      throw new Error('The program of the 3D figure does not fit its page.');
    }
    const data = c.figure_allocate(file.length);
    if (data === 0) {
      throw new Error('There is not enough memory for the 3D character.');
    }
    new Uint8Array(c.memory.buffer, data, file.length).set(file);
    if (c.figure_load(data, file.length) === 0) {
      const bytes = new Uint8Array(c.memory.buffer, c.figure_error());
      throw new Error(`The 3D character cannot be used. ${new TextDecoder().decode(bytes.slice(0, bytes.indexOf(0)))}`);
    }
  }

  /** Views of the buffers; made anew each time because the memory can move when it grows. */
  get input(): Float64Array {
    return new Float64Array(this.c.memory.buffer, this.c.figure_input(), In.values);
  }

  get output(): Float32Array {
    return new Float32Array(this.c.memory.buffer, this.c.figure_output(), Out.values);
  }

  get vertices(): Uint8Array {
    return new Uint8Array(this.c.memory.buffer, this.c.figure_vertices(), VERTEX_BYTES * this.c.figure_vertex_count());
  }

  get indices(): Uint32Array {
    return new Uint32Array(this.c.memory.buffer, this.c.figure_indices(), this.c.figure_index_count());
  }
}
