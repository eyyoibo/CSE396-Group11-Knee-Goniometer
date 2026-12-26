/**
 * Makes the character file small enough for a web page: positions and normals as
 * whole numbers, everything as differences, equal kinds of bytes together, deflate.
 * web/figure3d/character.ts turns it back into a character file (character.kgm),
 * which the C code then checks. Positions are kept to 0.03 mm.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

const zlib = require('zlib');

const HEADER = 24;
const VERTEX = 36;
const POSITION_STEPS = 20000; // per metre
const NORMAL_STEPS = 127;

/** Small differences of both signs become small numbers: 0, -1, 1, -2, ... */
const folded = (difference) => (difference < 0 ? -2 * difference - 1 : 2 * difference);

function packCharacter(file) {
  const u32 = (at) => file.readUInt32LE(at);
  if (file.toString('latin1', 0, 4) !== 'KGM1' || u32(4) !== 1) {
    throw new Error('character.kgm is not a character file of version 1.');
  }
  const [materials, joints, vertices, indices] = [8, 12, 16, 20].map(u32);
  const first = HEADER + 32 * materials + 40 * joints;
  const firstIndex = first + VERTEX * vertices;
  if (file.length !== firstIndex + 4 * indices) {
    throw new Error('character.kgm does not have the size its header says.');
  }

  const parts = [file.subarray(0, first)];
  /** Differences of a row of numbers, written as `bytes` planes. */
  const planes = (count, bytes, value) => {
    const out = Buffer.alloc(count * bytes);
    let before = 0;
    for (let i = 0; i < count; i += 1) {
      const now = value(i);
      const difference = folded(now - before);
      before = now;
      for (let b = 0; b < bytes; b += 1) {
        out[b * count + i] = (difference >>> (8 * b)) & 0xff;
      }
    }
    parts.push(out);
  };
  for (let k = 0; k < 3; k += 1) {
    planes(vertices, 3, (i) => Math.round(file.readFloatLE(first + VERTEX * i + 4 * k) * POSITION_STEPS));
  }
  for (let k = 3; k < 6; k += 1) {
    planes(vertices, 2, (i) => Math.round(file.readFloatLE(first + VERTEX * i + 4 * k) * NORMAL_STEPS));
  }
  for (let byte = 24; byte < VERTEX; byte += 1) {
    const out = Buffer.alloc(vertices);
    for (let i = 0; i < vertices; i += 1) {
      out[i] = file[first + VERTEX * i + byte];
    }
    parts.push(out);
  }
  planes(indices, 3, (i) => u32(firstIndex + 4 * i));
  return zlib.deflateSync(Buffer.concat(parts), { level: 9 });
}

module.exports = { packCharacter };
