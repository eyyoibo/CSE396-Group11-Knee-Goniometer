/**
 * @file deviceCommands.test.ts
 * @brief The R / F / G / D / C line commands (Module 2's device settings).
 */

import {
  buildAll,
  buildClamp,
  buildDirection,
  buildFilter,
  buildRate,
  buildRatio,
  DEFAULT_DEVICE_SETTINGS,
  DeviceCommandError,
  describeSettings,
  parseLine,
  validateSettings,
} from '../deviceCommands';

describe('device command builders', () => {
  it('formats each command as one newline-terminated line', () => {
    expect(buildRate(50)).toBe('R50\n');
    expect(buildFilter(0)).toBe('F0\n');
    expect(buildRatio(2)).toBe('G2\n');
    expect(buildRatio(1.25)).toBe('G1.25\n');
    expect(buildRatio(0.1 + 0.2)).toBe('G0.3\n');
    expect(buildDirection(1, -1)).toBe('D1,-1\n');
    expect(buildClamp(true)).toBe('C1\n');
    expect(buildClamp(false)).toBe('C0\n');
  });

  it('rejects out-of-range and non-integer values', () => {
    expect(() => buildRate(0)).toThrow(DeviceCommandError);
    expect(() => buildRate(201)).toThrow(DeviceCommandError);
    expect(() => buildRate(50.5)).toThrow('whole number');
    expect(() => buildFilter(10_001)).toThrow(DeviceCommandError);
    expect(() => buildRatio(0.05)).toThrow(DeviceCommandError);
    expect(() => buildRatio(Number.NaN)).toThrow(DeviceCommandError);
    expect(() => buildDirection(0, 1)).toThrow('+1 or -1');
  });

  it('sends the rate last', () => {
    expect(buildAll({ ...DEFAULT_DEVICE_SETTINGS, rateHz: 100, clamp: true })).toEqual([
      'F1000\n', 'G1\n', 'D1,1\n', 'C1\n', 'R100\n',
    ]);
  });

  it('validates a whole settings set in plain words', () => {
    expect(validateSettings(DEFAULT_DEVICE_SETTINGS)).toBeNull();
    expect(validateSettings({ ...DEFAULT_DEVICE_SETTINGS, rateHz: 500 })).toMatch(/Stream rate/);
  });

  it('describes settings for status lines', () => {
    expect(describeSettings({ ...DEFAULT_DEVICE_SETTINGS, rightDirection: -1 }))
      .toBe('50 Hz, filter 1000 ns, ratio 1, direction L+ R−, clamp off');
  });
});

describe('parseLine', () => {
  it('parses every command the firmware accepts', () => {
    expect(parseLine('R100')).toEqual({ letter: 'R', value: 100 });
    expect(parseLine(' f 2500 ')).toEqual({ letter: 'F', value: 2500 });
    expect(parseLine('G1.5')).toEqual({ letter: 'G', value: 1.5 });
    expect(parseLine('G.5')).toEqual({ letter: 'G', value: 0.5 });
    expect(parseLine('D-1, 1')).toEqual({ letter: 'D', value: [-1, 1] });
    expect(parseLine('C1')).toEqual({ letter: 'C', value: true });
    expect(parseLine('C0')).toEqual({ letter: 'C', value: false });
  });

  it('returns null for unknown, malformed or out-of-range lines', () => {
    ['', 'R', 'R0', 'R201', 'Rabc', 'F-1', 'G20', 'Gx', 'D1', 'D2,1', 'Da,b', 'C2', 'X5'].forEach((line) => {
      expect(parseLine(line)).toBeNull();
    });
  });
});
