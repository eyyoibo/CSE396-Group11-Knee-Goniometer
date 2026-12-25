/**
 * @file deviceCommands.ts
 * @brief Line commands that change the firmware's encoder settings live.
 *
 * One ASCII letter plus a value, terminated by '\n':
 *
 *   R<hz>    stream rate, 1-200 Hz            (TX_FREQ_HZ)
 *   F<ns>    PCNT glitch filter, 0-10000 ns   (0 = off)
 *   G<f>     brace ratio, knee angle per encoder shaft angle, 0.1-10
 *   D<l>,<r> counting direction of each encoder, +1 or -1
 *   C<0|1>   clamp the transmitted angle to [0, 180] degrees
 *
 * Nothing is written to flash: a power cycle returns to the config.h defaults.
 * libkg (core/src/commands.c) writes, reads and checks the lines, so a value
 * the firmware would refuse never reaches the link. The limits below are for
 * the form and the messages.
 */

import { libkg, Status } from '../../modules/knee-goniometer';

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

const LINE_CAPACITY = 32;

/** Builds one line, or throws with the reason in plain words. */
function build(letter: string, name: string, limits: string, a: number, b = 0): string {
  const line = new Uint8Array(LINE_CAPACITY);
  const length = libkg.commandBuild(letter.charCodeAt(0), a, b, line, LINE_CAPACITY);
  if (length === Status.format) {
    throw new DeviceCommandError(`${name} must be a whole number, got ${a}`);
  }
  if (length < 0) {
    throw new DeviceCommandError(`${name} must be ${limits}, got ${letter === 'D' ? `${a}, ${b}` : a}`);
  }
  return String.fromCharCode(...line.subarray(0, length));
}

/** The ratio as text for the status line (no trailing zeros). */
function formatRatio(value: number): string {
  return String(Number(value.toPrecision(6)));
}

export function buildRate(hz: number): string {
  return build('R', 'Stream rate', `between ${RATE_MIN_HZ} and ${RATE_MAX_HZ}`, hz);
}

export function buildFilter(nanoseconds: number): string {
  return build('F', 'Glitch filter', `between ${FILTER_MIN_NS} and ${FILTER_MAX_NS}`, nanoseconds);
}

export function buildRatio(ratio: number): string {
  return build('G', 'Brace ratio', `between ${RATIO_MIN} and ${RATIO_MAX}`, ratio);
}

export function buildDirection(left: number, right: number): string {
  return build('D', 'Directions', '+1 or -1', left, right);
}

export function buildClamp(enabled: boolean): string {
  return build('C', 'Clamp', 'on or off', enabled ? 1 : 0);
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

/**
 * Parses one command line without its terminator, e.g. "R50".
 * Returns null for an empty, unknown, malformed or out-of-range line.
 * Used by the simulator, which must obey the same commands as the firmware.
 */
export function parseLine(line: string): ParsedLine | null {
  const out = new Float64Array(5);
  const text = Uint8Array.from(line, (ch) => ch.charCodeAt(0));
  if (text.length === 0 || libkg.commandParse(text, text.length, out) !== Status.ok) {
    return null;
  }
  const [code, value, left, right, ratio] = out;
  const letter = String.fromCharCode(code);
  switch (letter) {
    case 'R':
    case 'F':
      return { letter, value };
    case 'G':
      return { letter, value: ratio };
    case 'D':
      return { letter, value: [left as Direction, right as Direction] };
    case 'C':
      return { letter, value: value === 1 };
    default:
      return null; // Z, S and P are single bytes, not lines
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
