/**
 * @file gaugeGeometry.test.ts
 * @brief Tests for the gauge geometry helpers.
 */

import { arcPath, pointOnArc, tickValues, valueToSweep } from '../gaugeGeometry';

describe('valueToSweep', () => {
  it('maps the range linearly onto 0..180 degrees', () => {
    expect(valueToSweep(0, 0, 150)).toBe(0);
    expect(valueToSweep(75, 0, 150)).toBe(90);
    expect(valueToSweep(150, 0, 150)).toBe(180);
  });

  it('clamps out-of-range values to the ends', () => {
    expect(valueToSweep(-12, 0, 150)).toBe(0);
    expect(valueToSweep(170, 0, 150)).toBe(180);
  });

  it('returns 0 for an invalid value or range', () => {
    expect(valueToSweep(Number.NaN, 0, 150)).toBe(0);
    expect(valueToSweep(Number.POSITIVE_INFINITY, 0, 150)).toBe(0);
    expect(valueToSweep(10, 50, 50)).toBe(0);
  });
});

describe('pointOnArc', () => {
  const cx = 100;
  const cy = 100;
  const r = 50;

  it('0 degrees is left, 90 is top, 180 is right', () => {
    const left = pointOnArc(cx, cy, r, 0);
    const top = pointOnArc(cx, cy, r, 90);
    const right = pointOnArc(cx, cy, r, 180);
    expect(left.x).toBeCloseTo(50);
    expect(left.y).toBeCloseTo(100);
    expect(top.x).toBeCloseTo(100);
    expect(top.y).toBeCloseTo(50); // In SVG y points down, so the top has a smaller y
    expect(right.x).toBeCloseTo(150);
    expect(right.y).toBeCloseTo(100);
  });
});

describe('arcPath', () => {
  it('builds the upper half-circle path from left to right', () => {
    expect(arcPath(100, 100, 50, 0, 180)).toBe('M 50 100 A 50 50 0 0 1 150 100');
  });

  it('places the end point of a partial arc correctly', () => {
    expect(arcPath(100, 100, 50, 0, 90)).toBe('M 50 100 A 50 50 0 0 1 100 50');
  });
});

describe('tickValues', () => {
  it('produces evenly spaced values including both ends', () => {
    expect(tickValues(0, 150, 30)).toEqual([0, 30, 60, 90, 120, 150]);
    expect(tickValues(0, 150, 10)).toHaveLength(16);
  });
});
