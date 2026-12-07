/**
 * @file SeriesStore.ts
 * @brief Fixed-size time series for the live charts, outside React state.
 *
 * Every encoder packet (up to 200 Hz) and every camera frame is appended
 * here at full rate into preallocated ring buffers (no allocation per
 * sample). Charts read a time window a few times per second and reduce it
 * to at most two points per pixel column with min/max decimation, so a
 * fast stream never slows the screen down.
 */

export interface Channel {
  readonly name: string;
}

export class RingSeries {
  private readonly t: Float64Array;

  private readonly v: Float64Array;

  private start = 0;

  private length = 0;

  constructor(readonly capacity: number) {
    this.t = new Float64Array(capacity);
    this.v = new Float64Array(capacity);
  }

  get size(): number {
    return this.length;
  }

  clear(): void {
    this.start = 0;
    this.length = 0;
  }

  push(time: number, value: number): void {
    const index = (this.start + this.length) % this.capacity;
    this.t[index] = time;
    this.v[index] = value;
    if (this.length < this.capacity) {
      this.length += 1;
    } else {
      this.start = (this.start + 1) % this.capacity;
    }
  }

  /** Latest sample, or null. */
  last(): { t: number; v: number } | null {
    if (this.length === 0) {
      return null;
    }
    const i = (this.start + this.length - 1) % this.capacity;
    return { t: this.t[i], v: this.v[i] };
  }

  /**
   * Samples with from <= t <= to, decimated to about `maxPoints` points:
   * each bucket keeps its lowest and highest value (in time order) so peaks
   * survive. NaN samples are kept as gaps.
   */
  window(from: number, to: number, maxPoints = 400): { t: number; v: number }[] {
    const out: { t: number; v: number }[] = [];
    if (this.length === 0) {
      return out;
    }
    // Binary search for the first index with t >= from (times are increasing).
    let lo = 0;
    let hi = this.length;
    while (lo < hi) {
      const mid = (lo + hi) >> 1;
      if (this.t[(this.start + mid) % this.capacity] < from) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    let end = lo;
    while (end < this.length && this.t[(this.start + end) % this.capacity] <= to) {
      end += 1;
    }
    const count = end - lo;
    if (count <= maxPoints) {
      for (let k = lo; k < end; k += 1) {
        const i = (this.start + k) % this.capacity;
        out.push({ t: this.t[i], v: this.v[i] });
      }
      return out;
    }
    const buckets = Math.max(1, Math.floor(maxPoints / 2));
    const per = count / buckets;
    for (let b = 0; b < buckets; b += 1) {
      const s = lo + Math.floor(b * per);
      const e = Math.min(end, lo + Math.floor((b + 1) * per));
      let minI = -1;
      let maxI = -1;
      let gap = -1;
      for (let k = s; k < e; k += 1) {
        const i = (this.start + k) % this.capacity;
        const value = this.v[i];
        if (!Number.isFinite(value)) {
          gap = i;
          continue;
        }
        if (minI < 0 || value < this.v[minI]) {
          minI = i;
        }
        if (maxI < 0 || value > this.v[maxI]) {
          maxI = i;
        }
      }
      if (minI < 0) {
        if (gap >= 0) {
          out.push({ t: this.t[gap], v: Number.NaN });
        }
        continue;
      }
      const first = this.t[minI] <= this.t[maxI] ? minI : maxI;
      const second = first === minI ? maxI : minI;
      out.push({ t: this.t[first], v: this.v[first] });
      if (second !== first) {
        out.push({ t: this.t[second], v: this.v[second] });
      }
    }
    return out;
  }
}

export type SeriesName =
  | 'leftAngle'
  | 'rightAngle'
  | 'leftCount'
  | 'rightCount'
  | 'leftVelocity'
  | 'rightVelocity'
  | 'cameraAngle'
  | 'cameraAnkle'
  | 'difference';

/** 60 s at 200 Hz for the encoder, 60 s at 30 fps for the camera. */
const CAPACITY: Record<SeriesName, number> = {
  leftAngle: 12_000,
  rightAngle: 12_000,
  leftCount: 12_000,
  rightCount: 12_000,
  leftVelocity: 12_000,
  rightVelocity: 12_000,
  cameraAngle: 2_000,
  cameraAnkle: 2_000,
  difference: 2_000,
};

export class SeriesStore {
  private readonly series = new Map<SeriesName, RingSeries>();

  constructor() {
    (Object.keys(CAPACITY) as SeriesName[]).forEach((name) => {
      this.series.set(name, new RingSeries(CAPACITY[name]));
    });
  }

  get(name: SeriesName): RingSeries {
    return this.series.get(name) as RingSeries;
  }

  push(name: SeriesName, t: number, v: number): void {
    this.get(name).push(t, v);
  }

  /** Inserts a gap (NaN) so a chart line breaks, e.g. after a pause or a leg change. */
  breakLine(name: SeriesName, t: number): void {
    const last = this.get(name).last();
    if (last !== null && Number.isFinite(last.v)) {
      this.get(name).push(t, Number.NaN);
    }
  }

  clear(...names: SeriesName[]): void {
    const list = names.length === 0 ? [...this.series.keys()] : names;
    list.forEach((n) => this.get(n).clear());
  }
}
