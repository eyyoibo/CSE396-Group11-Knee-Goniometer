/**
 * @file gaugeGeometry.test.ts
 * @brief Kadran geometri hesaplarinin testleri.
 */

import { arcPath, pointOnArc, tickValues, valueToSweep } from '../gaugeGeometry';

describe('valueToSweep', () => {
  it('araligi 0..180 dereceye dogrusal esler', () => {
    expect(valueToSweep(0, 0, 150)).toBe(0);
    expect(valueToSweep(75, 0, 150)).toBe(90);
    expect(valueToSweep(150, 0, 150)).toBe(180);
  });

  it('aralik disindaki degerleri uclara sikistirir', () => {
    expect(valueToSweep(-12, 0, 150)).toBe(0);
    expect(valueToSweep(170, 0, 150)).toBe(180);
  });

  it('gecersiz deger ve aralikta 0 dondurur', () => {
    expect(valueToSweep(Number.NaN, 0, 150)).toBe(0);
    expect(valueToSweep(Number.POSITIVE_INFINITY, 0, 150)).toBe(0);
    expect(valueToSweep(10, 50, 50)).toBe(0);
  });
});

describe('pointOnArc', () => {
  const cx = 100;
  const cy = 100;
  const r = 50;

  it('0 derece solda, 90 derece tepede, 180 derece sagdadir', () => {
    const left = pointOnArc(cx, cy, r, 0);
    const top = pointOnArc(cx, cy, r, 90);
    const right = pointOnArc(cx, cy, r, 180);
    expect(left.x).toBeCloseTo(50);
    expect(left.y).toBeCloseTo(100);
    expect(top.x).toBeCloseTo(100);
    expect(top.y).toBeCloseTo(50); // SVG'de y asagi dogru, tepe daha kucuk y
    expect(right.x).toBeCloseTo(150);
    expect(right.y).toBeCloseTo(100);
  });
});

describe('arcPath', () => {
  it('soldan saga ust yarim daire path uretir', () => {
    expect(arcPath(100, 100, 50, 0, 180)).toBe('M 50 100 A 50 50 0 0 1 150 100');
  });

  it('kismi yayin bitis noktasi dogru olur', () => {
    expect(arcPath(100, 100, 50, 0, 90)).toBe('M 50 100 A 50 50 0 0 1 100 50');
  });
});

describe('tickValues', () => {
  it('uclar dahil esit araliklarla deger uretir', () => {
    expect(tickValues(0, 150, 30)).toEqual([0, 30, 60, 90, 120, 150]);
    expect(tickValues(0, 150, 10)).toHaveLength(16);
  });
});
