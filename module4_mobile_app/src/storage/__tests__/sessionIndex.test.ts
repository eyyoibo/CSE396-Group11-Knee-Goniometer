/**
 * @file sessionIndex.test.ts
 * @brief Validation of index entries and recovery of summaries from samples.
 */

import { SessionSample, SessionSummary } from '../../recording/types';
import {
  idFromFileName,
  isValidSessionId,
  RECOVERED_DEVICE_NAME,
  sanitizeSummary,
  startedAtFromId,
  summaryFromSamples,
} from '../sessionIndex';

const ID = 'session_20261130_093005';

const VALID: SessionSummary = {
  id: ID,
  fileName: `${ID}.csv`,
  startedAt: 1_764_495_005_000,
  durationMs: 60_000,
  sampleCount: 3000,
  sourceKind: 'bluetooth',
  deviceName: 'ESP32_GONIOMETER',
  left: { min: 0, max: 95, mean: 40, rom: 95 },
  right: null,
  lostPackets: 2,
  truncated: false,
  subject: null,
  task: null,
  profileId: null,
  camera: null,
};

const sample = (seq: number, timestampMs: number, leftAngle: number, rightAngle: number): SessionSample => ({
  timestampMs, seq, leftCount: 0, rightCount: 0, leftAngle, rightAngle,
});

describe('session ids', () => {
  it('accepts generated ids and their suffixed forms only', () => {
    expect(isValidSessionId(ID)).toBe(true);
    expect(isValidSessionId(`${ID}_2`)).toBe(true);
    ['session_a', '../settings', `${ID}/x`, `${ID}.csv`, '', 42, null].forEach((bad) => {
      expect(isValidSessionId(bad)).toBe(false);
    });
  });

  it('extracts ids from CSV file names', () => {
    expect(idFromFileName(`${ID}.csv`)).toBe(ID);
    expect(idFromFileName(`${ID}_3.csv`)).toBe(`${ID}_3`);
    expect(idFromFileName('index.json')).toBeNull();
    expect(idFromFileName('session_bad.csv')).toBeNull();
  });

  it('reads the local start time from the id', () => {
    expect(startedAtFromId(ID)).toBe(new Date(2026, 10, 30, 9, 30, 5).getTime());
    expect(startedAtFromId('nope')).toBeNaN();
  });
});

describe('sanitizeSummary', () => {
  it('keeps a valid entry and rebuilds the file name from the id', () => {
    expect(sanitizeSummary(VALID)).toEqual(VALID);
    expect(sanitizeSummary({ ...VALID, fileName: '../../settings.json' })?.fileName).toBe(`${ID}.csv`);
  });

  it('rejects entries with a bad id, numbers or source', () => {
    [
      null,
      'text',
      [VALID],
      { ...VALID, id: '../x' },
      { ...VALID, startedAt: 'yesterday' },
      { ...VALID, durationMs: -1 },
      { ...VALID, sampleCount: Number.NaN },
      { ...VALID, lostPackets: undefined },
      { ...VALID, sourceKind: 'wifi' },
    ].forEach((bad) => expect(sanitizeSummary(bad)).toBeNull());
  });

  it('falls back to safe defaults for malformed display fields', () => {
    const out = sanitizeSummary({
      ...VALID,
      deviceName: 7,
      left: { min: 0, max: 'x', mean: 1, rom: 1 },
      right: 'none',
      truncated: 'yes',
      extra: 'ignored',
    });
    expect(out).toMatchObject({ deviceName: null, left: null, right: null, truncated: false });
    expect(out).not.toHaveProperty('extra');
  });
});

describe('summaryFromSamples', () => {
  it('recomputes duration, statistics and lost packets', () => {
    const out = summaryFromSamples(ID, [
      sample(5, 100, 10, 20),
      sample(6, 120, 30, Number.NaN),
      sample(9, 180, 20, 40),
    ]);
    expect(out).toMatchObject({
      id: ID,
      fileName: `${ID}.csv`,
      startedAt: startedAtFromId(ID),
      durationMs: 80,
      sampleCount: 3,
      sourceKind: 'bluetooth',
      deviceName: RECOVERED_DEVICE_NAME,
      lostPackets: 2,
      truncated: false,
    });
    expect(out.left).toEqual({ min: 10, max: 30, mean: 20, rom: 20 });
    expect(out.right).toEqual({ min: 20, max: 40, mean: 30, rom: 20 });
    // A recovered summary passes the same validation as a saved one.
    expect(sanitizeSummary(out)).toEqual(out);
  });

  it('handles an empty sample list', () => {
    expect(summaryFromSamples(ID, [])).toMatchObject({
      durationMs: 0, sampleCount: 0, lostPackets: 0, left: null, right: null,
    });
  });
});
