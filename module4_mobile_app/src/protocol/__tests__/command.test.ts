/**
 * @file command.test.ts
 * @brief Z/S/P command encoding tests.
 */

import { encodeCommand, isCommand } from '../command';

describe('encodeCommand', () => {
  it('encodes each command as a single ASCII byte', () => {
    expect(Array.from(encodeCommand('Z'))).toEqual([0x5a]);
    expect(Array.from(encodeCommand('S'))).toEqual([0x53]);
    expect(Array.from(encodeCommand('P'))).toEqual([0x50]);
  });
});

describe('isCommand', () => {
  it('accepts only Z, S and P', () => {
    expect(['Z', 'S', 'P'].every(isCommand)).toBe(true);
    expect(['z', 'X', '\n', ''].some(isCommand)).toBe(false);
  });
});
