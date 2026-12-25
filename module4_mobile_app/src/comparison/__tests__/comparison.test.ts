/**
 * @file comparison.test.ts
 * @brief Agreement statistics, encoder history, live comparison and pairing.
 */

import { agreement, cameraAgreement, errorGrade } from '../agreement';
import { CameraPairer, EncoderHistory, LiveComparison } from '../LiveComparison';

describe('agreement statistics', () => {
  const encoder = [10, 20, 30, 40];
  const camera = [12, 21, 33, 40];

  it('computes MAE, RMSE and bias of camera - encoder', () => {
    const s = agreement(encoder, camera);
    expect(s.n).toBe(4);
    expect(s.mae).toBeCloseTo(1.5, 9);
    expect(s.bias).toBeCloseTo(1.5, 9);
    expect(s.rmse).toBeCloseTo(Math.sqrt((4 + 1 + 9 + 0) / 4), 9);
  });

  it('computes the Bland-Altman bias and 95% limits with the sample SD', () => {
    const ba = agreement(encoder, camera);
    const sd = Math.sqrt(((0.5 ** 2) + (0.5 ** 2) + (1.5 ** 2) + (1.5 ** 2)) / 3);
    expect(ba.sd).toBeCloseTo(sd, 9);
    expect(ba.upperLoa).toBeCloseTo(1.5 + 1.96 * sd, 9);
    expect(ba.lowerLoa).toBeCloseTo(1.5 - 1.96 * sd, 9);
  });

  it('skips invalid pairs and reports NaN without data', () => {
    expect(agreement([1, Number.NaN], [2, 5]).n).toBe(1);
    expect(agreement([], [])).toMatchObject({ n: 0 });
    expect(agreement([], []).rmse).toBeNaN();
    expect(agreement([1], [3]).sd).toBe(0); // one pair has no spread (as Module 2)
    expect(agreement([], []).bias).toBeNaN();
  });

  it('finds the difference where the encoder peaks', () => {
    expect(agreement([10, 95, 30], [12, 90, 31])).toMatchObject({ peakFlexion: 95, peakDiscrepancy: -5 });
    expect(agreement([], []).peakFlexion).toBeNaN();
  });

  it('grades errors like Module 2 (under 3 good, up to 6 fair)', () => {
    expect(errorGrade(2.9)).toBe('good');
    expect(errorGrade(-4)).toBe('fair');
    expect(errorGrade(6.5)).toBe('poor');
    expect(errorGrade(Number.NaN)).toBe('none');
  });

  it('builds the stored session agreement', () => {
    expect(cameraAgreement(encoder, camera)).toMatchObject({ n: 4, bias: 1.5, peakFlexion: 40, peakDiscrepancy: 0 });
    expect(cameraAgreement([], [])).toBeNull();
  });
});

describe('EncoderHistory', () => {
  it('maps device time to phone time with the smallest offset and interpolates', () => {
    const h = new EncoderHistory();
    // Device clock 1000 ms behind the phone; the second packet arrives 15 ms late.
    expect(h.add(1000, 0, 0, 0)).toBe(1000);
    h.add(1035, 20, 20, 10);
    h.add(1040, 40, 40, 20);
    expect(h.latestTime).toBe(1040);
    expect(h.valueAt(1010, 'left')).toBeCloseTo(10, 9);
    expect(h.valueAt(1030, 'right')).toBeCloseTo(15, 9);
    expect(h.valueAt(1040, 'left')).toBe(40);
    expect(h.valueAt(990, 'left')).toBeNaN();
    expect(h.valueAt(1050, 'left')).toBeNaN();
  });

  it('does not interpolate across a gap and restarts when the ESP32 resets', () => {
    const h = new EncoderHistory(15_000, 500, 60);
    h.add(0, 0, 0, 0);
    h.add(100, 100, 100, 100);
    expect(h.valueAt(50, 'left')).toBeNaN();
    h.add(200, 5, 1, 1); // timestamp went backwards
    expect(h.valueAt(50, 'left')).toBeNaN();
    expect(h.latestTime).toBe(200);
  });

  it('handles the uint32 wrap of the device clock and drops old samples', () => {
    const h = new EncoderHistory(100);
    const top = 2 ** 32 - 10;
    h.add(0, top, 1, 1);
    const t = h.add(20, 10, 2, 2); // wrapped: 20 ms later
    expect(t).toBe(20);
    h.add(200, 190, 3, 3);
    expect(h.valueAt(0, 'left')).toBeNaN();
    h.reset();
    expect(h.latestTime).toBeNull();
  });

  it('keeps times strictly increasing', () => {
    const h = new EncoderHistory();
    h.add(1000, 0, 0, 0);
    const second = h.add(900, 0.0001, 0, 0); // a smaller offset moves the mapping back
    expect(second).toBeGreaterThan(900);
  });
});

describe('times since 1970', () => {
  const NOW = new Date(2026, 11, 7, 10, 0, 0).getTime();

  it('interpolates across a gap of exactly 60 ms, but not of 61 ms', () => {
    for (let start = 0; start < 5000; start += 37) {
      const h = new EncoderHistory();
      expect(h.add(NOW + start, start, 10, 0)).toBe(NOW + start);
      h.add(NOW + start + 60, start + 60, 16, 0);
      expect(h.valueAt(NOW + start + 30, 'left')).toBeCloseTo(13, 6);
      expect(h.valueAt(NOW + start + 60, 'left')).toBe(16);
      h.add(NOW + start + 121, start + 121, 20, 0);
      expect(h.valueAt(NOW + start + 100, 'left')).toBeNaN();
    }
  });

  it('pairs a frame of the same ms as the newest packet at once', () => {
    const history = new EncoderHistory();
    const pairer = new CameraPairer(history, new LiveComparison());
    for (let i = 0; i < 500; i += 1) {
      const t = NOW + i * 20;
      history.add(t + (i % 7), 1_000_000 + i * 20, i / 10, 0);
      pairer.push(t, 'left', 0);
      const [pair] = pairer.process(t + 7);
      expect(pair.t).toBe(t);
      expect(pair.encoder).toBe(i / 10);
    }
  });

  it('pairs a camera that started long before the encoder', () => {
    const history = new EncoderHistory();
    const comparison = new LiveComparison();
    const pairer = new CameraPairer(history, comparison);
    pairer.push(NOW, 'left', 1);
    expect(pairer.process(NOW + 600)).toHaveLength(1);
    const later = NOW + 3 * 3600 * 1000;
    const other = new EncoderHistory();
    other.add(later, 0, 30, 0);
    other.add(later + 20, 20, 32, 0);
    pairer.history = other;
    pairer.push(later + 10, 'left', 33);
    const [pair] = pairer.process(later + 20);
    expect(pair).toMatchObject({ t: later + 10, side: 'left', camera: 33 });
    expect(pair.encoder).toBeCloseTo(31, 9);
    expect(comparison.windowStats()).toMatchObject({ n: 1, validFraction: 1 });
  });
});

describe('LiveComparison', () => {
  it('keeps a 5 s window and the whole session', () => {
    const c = new LiveComparison(5000);
    c.add(0, 'left', 10, 12);
    c.add(1000, 'left', 20, Number.NaN);
    c.add(7000, 'left', 30, 31);
    const w = c.windowStats();
    expect(w.n).toBe(1);
    expect(w.bias).toBeCloseTo(1, 9);
    expect(w.validFraction).toBe(1);
    const s = c.sessionStats();
    expect(s.n).toBe(2);
    expect(s.bias).toBeCloseTo(1.5, 9);
    expect(s.peakFlexion).toBe(30);
    expect(Array.from(c.sessionPairs().encoder)).toEqual([10, 30]);
    c.reset();
    expect(c.windowStats()).toMatchObject({ n: 0, validFraction: 0 });
  });

  it('gives new lists of session pairs, so that the open plot is drawn again', () => {
    const c = new LiveComparison();
    c.add(0, 'left', 10, 12);
    const before = c.sessionPairs();
    c.add(20, 'left', 11, 12);
    const after = c.sessionPairs();
    expect(before.encoder).toHaveLength(1);
    expect(after.encoder).toHaveLength(2);
    expect(after.encoder).not.toBe(before.encoder);
    expect(after.camera).not.toBe(before.camera);
  });

  it('stops adding session pairs at the limit', () => {
    const c = new LiveComparison(5000, 2);
    [1, 2, 3].forEach((i) => c.add(i, 'right', i, i));
    expect(c.sessionStats().n).toBe(2);
  });
});

describe('CameraPairer', () => {
  it('waits for encoder coverage, then pairs at the camera time', () => {
    const history = new EncoderHistory();
    const comparison = new LiveComparison();
    const pairer = new CameraPairer(history, comparison, 500);
    history.add(0, 0, 0, 0);
    history.add(20, 20, 20, 0);
    pairer.push(30, 'left', 33);
    expect(pairer.process(35)).toEqual([]); // encoder not there yet
    history.add(40, 40, 40, 0);
    const [pair] = pairer.process(45);
    expect(pair).toMatchObject({ t: 30, side: 'left', camera: 33 });
    expect(pair.encoder).toBeCloseTo(30, 9);
    expect(pair.diff).toBeCloseTo(3, 9);
  });

  it('gives up after the wait limit and counts the sample as unpaired', () => {
    const history = new EncoderHistory();
    const comparison = new LiveComparison();
    const pairer = new CameraPairer(history, comparison, 500);
    pairer.push(0, 'right', 10);
    const [pair] = pairer.process(600);
    expect(pair.encoder).toBeNaN();
    expect(comparison.windowStats().validFraction).toBe(0);
    pairer.push(700, 'right', 1);
    pairer.reset();
    expect(pairer.process(5000)).toEqual([]);
  });
});
