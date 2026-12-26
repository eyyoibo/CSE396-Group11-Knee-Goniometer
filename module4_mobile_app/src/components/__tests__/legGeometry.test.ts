import { displayedFlexion, displayedLegSummary } from '../legGeometry';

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
