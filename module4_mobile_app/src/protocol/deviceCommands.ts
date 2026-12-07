/**
 * @file deviceCommands.ts
 * @brief Line commands that change the firmware's encoder settings live.
 *
 * Mirrors shared/device_commands.py, which the desktop app (Module 2) uses.
 * One ASCII letter plus a value, terminated by '\n':
 *
 *   R<hz>    stream rate, 1-200 Hz            (TX_FREQ_HZ)
 *   F<ns>    PCNT glitch filter, 0-10000 ns   (0 = off)
 *   G<f>     brace ratio, knee angle per encoder shaft angle, 0.1-10
 *   D<l>,<r> counting direction of each encoder, +1 or -1
 *   C<0|1>   clamp the transmitted angle to [0, 180] degrees
 *
 * Nothing is written to flash: a power cycle returns to the config.h defaults.
 * Values outside these limits are refused here, before anything reaches the
 * link, with the same limits the firmware enforces.
 */

export const LINE_TERMINATOR = '\n';

export const RATE_MIN_HZ = 1;
export const RATE_MAX_HZ = 200;
export const FILTER_MIN_NS = 0;
export const FILTER_MAX_NS = 10_000;
export const RATIO_MIN = 0.1;
export const RATIO_MAX = 10;

export type Direction = 1 | -1;

/** The five settings the firmware accepts at run time. */
export interface DeviceSettings {
  rateHz: number;
  filterNs: number;
  ratio: number;
  leftDirection: Direction;
  rightDirection: Direction;
  clamp: boolean;
}

/** The config.h defaults the firmware boots with. */
export const DEFAULT_DEVICE_SETTINGS: DeviceSettings = {
  rateHz: 50,
  filterNs: 1000,
  ratio: 1,
  leftDirection: 1,
  rightDirection: 1,
  clamp: false,
};

export class DeviceCommandError extends Error {}

function checkRange(name: string, value: number, low: number, high: number): void {
  if (!Number.isFinite(value) || value < low || value > high) {
    throw new DeviceCommandError(`${name} must be between ${low} and ${high}, got ${value}`);
  }
}

function checkInteger(name: string, value: number): void {
  if (!Number.isInteger(value)) {
    throw new DeviceCommandError(`${name} must be a whole number, got ${value}`);
  }
}

/** Formats a number like Python's '%g' for the values used here (no trailing zeros). */
function formatRatio(value: number): string {
  return String(Number(value.toPrecision(6)));
}

export function buildRate(hz: number): string {
  checkInteger('Stream rate', hz);
  checkRange('Stream rate', hz, RATE_MIN_HZ, RATE_MAX_HZ);
  return `R${hz}${LINE_TERMINATOR}`;
}

export function buildFilter(nanoseconds: number): string {
  checkInteger('Glitch filter', nanoseconds);
  checkRange('Glitch filter', nanoseconds, FILTER_MIN_NS, FILTER_MAX_NS);
  return `F${nanoseconds}${LINE_TERMINATOR}`;
}

export function buildRatio(ratio: number): string {
  checkRange('Brace ratio', ratio, RATIO_MIN, RATIO_MAX);
  return `G${formatRatio(ratio)}${LINE_TERMINATOR}`;
}

export function buildDirection(left: number, right: number): string {
  if ((left !== 1 && left !== -1) || (right !== 1 && right !== -1)) {
    throw new DeviceCommandError(`Directions must be +1 or -1, got ${left}, ${right}`);
  }
  return `D${left},${right}${LINE_TERMINATOR}`;
}

export function buildClamp(enabled: boolean): string {
  return `C${enabled ? 1 : 0}${LINE_TERMINATOR}`;
}

/**
 * All five commands for a settings set, the rate last (as the desktop app
 * does), so the stream only speeds up once the other values are in place.
 * Throws DeviceCommandError before returning anything if a value is invalid.
 */
export function buildAll(settings: DeviceSettings): string[] {
  return [
    buildFilter(settings.filterNs),
    buildRatio(settings.ratio),
    buildDirection(settings.leftDirection, settings.rightDirection),
    buildClamp(settings.clamp),
    buildRate(settings.rateHz),
  ];
}

export type ParsedLine =
  | { letter: 'R' | 'F'; value: number }
  | { letter: 'G'; value: number }
  | { letter: 'D'; value: [Direction, Direction] }
  | { letter: 'C'; value: boolean };

const INTEGER = /^[+-]?\d+$/;
const DECIMAL = /^[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?$/;

/**
 * Parses one command line without its terminator, e.g. "R50".
 * Returns null for an empty, unknown, malformed or out-of-range line.
 * Used by the simulator, which must obey the same commands as the firmware.
 */
export function parseLine(line: string): ParsedLine | null {
  const text = line.trim();
  if (text.length < 2) {
    return null;
  }
  const letter = text[0].toUpperCase();
  const rest = text.slice(1).trim();
  switch (letter) {
    case 'R':
    case 'F': {
      if (!INTEGER.test(rest)) {
        return null;
      }
      const value = Number(rest);
      const [low, high] = letter === 'R' ? [RATE_MIN_HZ, RATE_MAX_HZ] : [FILTER_MIN_NS, FILTER_MAX_NS];
      return value >= low && value <= high ? { letter, value } : null;
    }
    case 'G': {
      if (!DECIMAL.test(rest)) {
        return null;
      }
      const value = Number(rest);
      return value >= RATIO_MIN && value <= RATIO_MAX ? { letter, value } : null;
    }
    case 'D': {
      const parts = rest.split(',');
      if (parts.length !== 2 || !parts.every((p) => INTEGER.test(p.trim()))) {
        return null;
      }
      const [l, r] = parts.map((p) => Number(p.trim()));
      if ((l !== 1 && l !== -1) || (r !== 1 && r !== -1)) {
        return null;
      }
      return { letter, value: [l as Direction, r as Direction] };
    }
    case 'C':
      return rest === '0' || rest === '1' ? { letter, value: rest === '1' } : null;
    default:
      return null;
  }
}

/** Checks a settings set and returns the first problem in plain words, or null. */
export function validateSettings(settings: DeviceSettings): string | null {
  try {
    buildAll(settings);
    return null;
  } catch (e) {
    return e instanceof Error ? e.message : String(e);
  }
}

/** Short form for status lines, e.g. "50 Hz · filter 1000 ns · ratio 1 · L+ R- · clamp off". */
export function describeSettings(s: DeviceSettings): string {
  const sign = (d: Direction) => (d === 1 ? '+' : '−');
  return `${s.rateHz} Hz, filter ${s.filterNs} ns, ratio ${formatRatio(s.ratio)}, `
    + `direction L${sign(s.leftDirection)} R${sign(s.rightDirection)}, clamp ${s.clamp ? 'on' : 'off'}`;
}
