import { displayedFlexion, displayedLegSummary, legSegments, poseFlexion } from '../legGeometry';

describe('displayedFlexion', () => {
  it('keeps positive angles and turns negatives into 0', () => {
    expect(displayedFlexion(87.4)).toBe(87.4);
    expect(displayedFlexion(0)).toBe(0);
    expect(displayedFlexion(-12)).toBe(0);
    expect(displayedFlexion(Number.NaN)).toBeNaN();
  });
});

describe('displayedLegSummary', () => {
  it('drops a negative minimum so the ROM is only the bend above straight', () => {
    expect(displayedLegSummary({ min: -8, max: 90, mean: 40, rom: 98 })).toEqual({
      min: 0,
      max: 90,
      mean: 40,
      rom: 90,
    });
  });
});

describe('legSegments', () => {
  it('hangs the shank straight down at 0 degrees and at a negative angle', () => {
    const straight = legSegments(200, 0);
    const negative = legSegments(200, -20);
    expect(straight.ankle.x).toBeCloseTo(straight.knee.x);
    expect(straight.ankle.y).toBeGreaterThan(straight.knee.y);
    expect(negative.ankle.x).toBeCloseTo(straight.ankle.x);
    expect(negative.ankle.y).toBeCloseTo(straight.ankle.y);
  });

  it('brings the foot forward at 90 degrees and does not pass the bent limit', () => {
    const bent = legSegments(200, 90);
    const limit = legSegments(200, 150);
    const past = legSegments(200, 200);
    expect(bent.ankle.x).toBeGreaterThan(bent.knee.x);
    expect(bent.ankle.y).toBeCloseTo(bent.knee.y);
    expect(past.ankle.x).toBeCloseTo(limit.ankle.x);
    expect(past.ankle.y).toBeCloseTo(limit.ankle.y);
    expect(poseFlexion(200)).toBe(150);
  });
});
