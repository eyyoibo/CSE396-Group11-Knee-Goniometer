/**
 * @file command.test.ts
 * @brief Z/S/P komut kodlama testleri.
 */

import { encodeCommand, isCommand } from '../command';

describe('encodeCommand', () => {
  it('komutlari tek ASCII bayta cevirir', () => {
    expect(Array.from(encodeCommand('Z'))).toEqual([0x5a]);
    expect(Array.from(encodeCommand('S'))).toEqual([0x53]);
    expect(Array.from(encodeCommand('P'))).toEqual([0x50]);
  });
});

describe('isCommand', () => {
  it('yalnizca Z, S ve P kabul edilir', () => {
    expect(['Z', 'S', 'P'].every(isCommand)).toBe(true);
    expect(['z', 'X', '\n', ''].some(isCommand)).toBe(false);
  });
});
