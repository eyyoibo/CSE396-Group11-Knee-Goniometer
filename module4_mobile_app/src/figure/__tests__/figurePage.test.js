/**
 * @file figurePage.test.js
 * @brief The code of the 3D page that needs no graphics card: the packed character,
 *        its C code, where the figures stand and what the page accepts.
 */

/* global Buffer, __dirname, describe, expect, it */
import fs from 'fs';
import path from 'path';
import zlib from 'zlib';

import { ANGLE_KNEE } from '../../../modules/knee-goniometer';
import { FIGURE_CHARACTER, FIGURE_SHADERS, FIGURE_WASM } from '../../generated/figureAssets';
import { figurePage } from '../../web/figurePage';
import { Character, In, Label, MUSCLES, Out, unpackCharacter, VERTEX_BYTES } from '../../../web/figure3d/character';
import { Change, eased, placeFigures, readFigures, Resolution } from '../../../web/figure3d/figures';
import { rgb, stoolMesh, WORDS } from '../../../web/figure3d/scene';

const packed = new Uint8Array(zlib.inflateSync(Buffer.from(FIGURE_CHARACTER, 'base64')));
const original = fs.readFileSync(path.join(__dirname, '../../../../module2_desktop/assets/character.kgm'));

describe('character', () => {
  it('comes back as the file of the desktop, positions within 0.03 mm', () => {
    const file = unpackCharacter(packed);
    expect(file.length).toBe(original.length);
    const [materials, joints, vertices] = [8, 12, 16].map((at) => original.readUInt32LE(at));
    const first = 24 + 32 * materials + 40 * joints;
    const copy = Buffer.from(file.buffer);
    expect(copy.subarray(0, first).equals(original.subarray(0, first))).toBe(true);
    expect(copy.subarray(first + VERTEX_BYTES * vertices).equals(original.subarray(first + VERTEX_BYTES * vertices))).toBe(true);
    let position = 0;
    let normal = 0;
    let skin = 0;
    for (let i = 0; i < vertices; i += 1) {
      const at = first + VERTEX_BYTES * i;
      for (let k = 0; k < 6; k += 1) {
        const error = Math.abs(copy.readFloatLE(at + 4 * k) - original.readFloatLE(at + 4 * k));
        if (k < 3) {
          position = Math.max(position, error);
        } else {
          normal = Math.max(normal, error);
        }
      }
      skin += copy.compare(original, at + 24, at + VERTEX_BYTES, at + 24, at + VERTEX_BYTES) === 0 ? 0 : 1;
    }
    expect(position).toBeLessThan(0.00003);
    expect(normal).toBeLessThan(0.02);
    expect(skin).toBe(0);
  });

  it('is posed by the C code of the desktop', () => {
    const character = new Character(new Uint8Array(Buffer.from(FIGURE_WASM, 'base64')), unpackCharacter(packed));
    const pose = (left) => {
      const { input } = character;
      input.fill(0);
      input[In.angles + ANGLE_KNEE] = left;
      input[In.zoom] = 1;
      input[In.width] = 400;
      input[In.height] = 500;
      input[In.cameraSide] = -1;
      character.c.figure_pose();
      return Array.from(character.output);
    };
    const straight = pose(0);
    const bent = pose(90);
    expect(straight).toHaveLength(Out.values);
    expect(straight.every(Number.isFinite)).toBe(true);
    expect(bent).not.toEqual(straight);
    // The left thigh works when the left knee carries the body; the right one rests.
    const quadriceps = (out) => out.slice(Out.tension + 2, Out.tension + 4);
    expect(quadriceps(straight)).toEqual([0, 0]);
    expect(quadriceps(bent)).not.toEqual([0, 0]);
    expect(Out.values - Out.tension).toBe(2 * MUSCLES);
    expect(character.vertices.length).toBeGreaterThan(1000 * VERTEX_BYTES);
    expect(character.indices.reduce((a, b) => Math.max(a, b))).toBeLessThan(character.vertices.length / VERTEX_BYTES);
    expect(Label.upper).toBeGreaterThan(Label.pictureHeight);
  });

  it('has a number for every word of the shaders', () => {
    const character = new Character(new Uint8Array(Buffer.from(FIGURE_WASM, 'base64')), unpackCharacter(packed));
    const code = Object.values(FIGURE_SHADERS).join('\n').replace(/\/\*[^]*?\*\/|\/\/.*/g, '');
    const constants = [...code.matchAll(/const \w+ ([A-Z_]+)/g)].map((m) => m[1]);
    const words = new Set([...code.matchAll(/\b[A-Z][A-Z_]+\b/g)].map((m) => m[0]));
    const known = [...WORDS, ...constants, 'MATERIALS', 'CAPSULES'];
    expect([...words].filter((word) => !known.includes(word))).toEqual([]);
    expect(WORDS.map((_, i) => character.c.figure_shader_number(i)).every(Number.isFinite)).toBe(true);
    expect(character.c.figure_shader_number(WORDS.length)).toBeNaN();
    expect(character.c.figure_shader_number(WORDS.indexOf('TENSIONS'))).toBe(2 * MUSCLES);
  });

  it('has its left knee on the right when it is seen from the front, with the labels outside', () => {
    const character = new Character(new Uint8Array(Buffer.from(FIGURE_WASM, 'base64')), unpackCharacter(packed));
    const { input } = character;
    input.fill(0);
    input.set([1, 1, 400, 500, -1], In.turn);
    character.c.figure_pose();
    const [left, , right] = character.output.slice(Out.knee, Out.knee + 4);
    expect(left).toBeGreaterThan(right + 10);
    input.fill(0);
    input.set([left, right, 300, 300, 1, 1, 1, -1, 30, 60, 24, 400, 500, 1]);
    character.c.figure_labels();
    const [leftLabel, , rightLabel] = character.output.slice(0, 3);
    expect(leftLabel).toBeGreaterThan(left);
    expect(rightLabel + 60).toBeLessThan(right);
  });

  it('is refused with the reason if it is damaged', () => {
    const file = unpackCharacter(packed);
    file[0] = 0;
    expect(() => new Character(new Uint8Array(Buffer.from(FIGURE_WASM, 'base64')), file))
      .toThrow(/^The 3D character cannot be used\. ./);
  });
});

describe('figures of the page', () => {
  it('stand side by side or below each other, as large as possible', () => {
    expect(placeFigures(1, 360, 300)).toEqual([{ x: 0, y: 0, width: 360, height: 300 }]);
    expect(placeFigures(2, 800, 300).map((b) => [b.x, b.y])).toEqual([[0, 0], [400, 0]]);
    expect(placeFigures(2, 300, 900).map((b) => [b.x, b.y])).toEqual([[0, 0], [0, 450]]);
  });

  it('are read from a message, and nonsense does no harm', () => {
    expect(readFigures(null)).toBeNull();
    expect(readFigures({ type: 'status' })).toBeNull();
    const [figure] = readFigures({
      type: 'figures',
      figures: [{ angles: [1, 'x'], nearSide: 0, labels: [12, null], cameraLeg: { side: 1, knee: 5 }, title: 3 }, {}, {}],
    }) ?? [];
    expect(figure.angles).toEqual([1, ...new Array(13).fill(0)]);
    expect(figure).toMatchObject({
      nearSide: 0, fromFront: false, sitting: false, labels: [12, null], cameraLeg: { side: 1, knee: 5 }, title: '', message: '',
    });
    expect(readFigures({ type: 'figures', figures: [{}, {}, {}] })).toHaveLength(2);
  });

  it('get a lower resolution only if the phone is too slow for a while', () => {
    const resolution = new Resolution();
    const wait = (ms, times) => Array.from({ length: times }, () => resolution.add(ms));
    wait(16, 60);
    wait(500, 3);
    wait(16, 27);
    expect(resolution.ratio(3)).toBe(2);
    wait(60, 30);
    expect(resolution.ratio(3)).toBe(1.5);
    expect(resolution.ratio(1)).toBe(1);
    wait(60, 90);
    expect(resolution.ratio(3)).toBe(1);
  });

  it('change softly', () => {
    expect([0, 0.5, 1, 2].map(eased)).toEqual([0, expect.closeTo(0.5, 9), 1, 1]);
    const change = new Change(100);
    expect(change.at(0)).toBe(1);
    change.begin(0, 0.5);
    expect(change.at(0)).toBe(0.5);
    expect(change.running(99)).toBe(true);
    expect(change.at(100)).toBe(1);
  });

  it('have a stool with unit normals', () => {
    const { vertices, indices } = stoolMesh(0.18);
    const view = new DataView(vertices.buffer);
    for (let at = 0; at < vertices.length; at += VERTEX_BYTES) {
      expect(Math.hypot(...[12, 16, 20].map((o) => view.getFloat32(at + o, true)))).toBeCloseTo(1, 4);
    }
    expect(Math.max(...indices)).toBeLessThan(vertices.length / VERTEX_BYTES);
    expect(rgb('#ff0000')[0]).toBeGreaterThan(rgb('#7f0000')[0]);
  });

  it('are in one page that loads nothing from the network', () => {
    const html = figurePage();
    expect(html.startsWith('<!DOCTYPE html>')).toBe(true);
    expect(html).not.toMatch(/(src|href)="https?:/);
  });
});
