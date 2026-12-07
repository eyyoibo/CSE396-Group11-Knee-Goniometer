/**
 * @file linkAndSeries.test.ts
 * @brief Link health statistics and the ring-buffer chart series.
 */

import { LinkStats } from '../LinkStats';
import { RingSeries, SeriesStore } from '../SeriesStore';

describe('LinkStats', () => {
  it('measures rate, loss and the device time step', () => {
    const link = new LinkStats(2000);
    for (let i = 0; i < 51; i += 1) {
      if (i !== 10 && i !== 11) {
        link.update(i, i * 20, 1000 + i * 20);
      }
    }
    const s = link.snapshot(2000);
    expect(s.rateHz).toBeCloseTo((48 * 1000) / 1000, 6);
    expect(s.received).toBe(49);
    expect(s.lost).toBe(2);
    expect(s.lossPercent).toBeCloseTo((100 * 2) / 51, 9);
    expect(s.deviceDtMeanMs).toBe(20);
    expect(s.deviceDtMaxMs).toBe(20);
    expect(s.ageS).toBeCloseTo(0, 9);
    expect(s.restarts).toBe(0);
  });

  it('counts a restart when the sequence number goes back', () => {
    const link = new LinkStats();
    link.update(100, 2000, 0);
    link.update(101, 2020, 20);
    link.update(0, 0, 40);
    const s = link.snapshot(1040);
    expect(s.restarts).toBe(1);
    expect(s.lost).toBe(0);
    expect(s.ageS).toBeCloseTo(1, 9);
  });

  it('reports empty values before data and after a reset', () => {
    const link = new LinkStats();
    expect(link.snapshot(0)).toMatchObject({ rateHz: 0, received: 0, lossPercent: 0 });
    expect(link.snapshot(0).deviceDtMeanMs).toBeNaN();
    link.update(1, 1, 1);
    link.reset();
    expect(link.snapshot(10).received).toBe(0);
  });

  it('ignores implausible device steps and forgets arrivals outside the window', () => {
    const link = new LinkStats(100);
    link.update(1, 0, 0);
    link.update(2, 20_000, 20);
    expect(link.snapshot(20).deviceDtMeanMs).toBeNaN();
    expect(link.snapshot(1000).rateHz).toBe(0);
  });
});

describe('RingSeries', () => {
  it('overwrites the oldest samples when full', () => {
    const r = new RingSeries(3);
    [1, 2, 3, 4].forEach((i) => r.push(i, i * 10));
    expect(r.size).toBe(3);
    expect(r.window(0, 10)).toEqual([{ t: 2, v: 20 }, { t: 3, v: 30 }, { t: 4, v: 40 }]);
    expect(r.last()).toEqual({ t: 4, v: 40 });
    r.clear();
    expect(r.last()).toBeNull();
    expect(r.window(0, 10)).toEqual([]);
  });

  it('returns only the asked time range', () => {
    const r = new RingSeries(100);
    for (let i = 0; i < 50; i += 1) {
      r.push(i, i);
    }
    const w = r.window(10, 12);
    expect(w.map((p) => p.t)).toEqual([10, 11, 12]);
  });

  it('decimates long ranges keeping peaks, valleys and gaps', () => {
    const r = new RingSeries(2000);
    for (let i = 0; i < 1000; i += 1) {
      r.push(i, i === 500 ? 999 : i >= 800 && i < 900 ? Number.NaN : Math.sin(i / 10));
    }
    const w = r.window(0, 1000, 100);
    expect(w.length).toBeLessThanOrEqual(100);
    expect(Math.max(...w.filter((p) => Number.isFinite(p.v)).map((p) => p.v))).toBe(999);
    expect(w.some((p) => Number.isNaN(p.v))).toBe(true);
    for (let i = 1; i < w.length; i += 1) {
      expect(w[i].t).toBeGreaterThanOrEqual(w[i - 1].t);
    }
  });
});

describe('SeriesStore', () => {
  it('pushes, breaks lines once and clears', () => {
    const store = new SeriesStore();
    store.push('leftAngle', 0, 10);
    store.breakLine('leftAngle', 1);
    store.breakLine('leftAngle', 2); // already broken
    expect(store.get('leftAngle').size).toBe(2);
    store.breakLine('cameraAngle', 1); // empty: nothing to break
    expect(store.get('cameraAngle').size).toBe(0);
    store.push('cameraAngle', 0, 1);
    store.clear('leftAngle');
    expect(store.get('leftAngle').size).toBe(0);
    expect(store.get('cameraAngle').size).toBe(1);
    store.clear();
    expect(store.get('cameraAngle').size).toBe(0);
  });
});
