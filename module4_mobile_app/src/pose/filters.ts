/**
 * @file filters.ts
 * @brief Causal display filters for the camera angle (port of Module 3).
 *
 * The camera display chain is the one Module 2's camera view uses:
 * a running median removes single-frame MediaPipe jumps, then a 2nd-order
 * Butterworth low-pass calms the jitter. Both are causal (past samples only)
 * so they run live; MAE / RMSE use the raw angle by default because the
 * filters add delay.
 *
 * Butterworth coefficients (bilinear transform with pre-warping):
 *   K = tan(pi * fc / fs),  n = 1 / (1 + sqrt(2) K + K^2)
 *   b0 = K^2 n,  b1 = 2 b0,  b2 = b0
 *   a1 = 2 (K^2 - 1) n,  a2 = (1 - sqrt(2) K + K^2) n
 * Run as a transposed direct form II; the state starts in steady state at
 * the first value, so the output does not ramp up from zero.
 */

export interface BiquadCoefficients {
  b0: number;
  b1: number;
  b2: number;
  a1: number;
  a2: number;
}

export function butterworthLowpass(cutoffHz: number, sampleHz: number): BiquadCoefficients {
  if (!(cutoffHz > 0 && cutoffHz < sampleHz / 2)) {
    throw new RangeError('The cutoff must be between 0 and half the sample rate.');
  }
  const k = Math.tan((Math.PI * cutoffHz) / sampleHz);
  const n = 1 / (1 + Math.SQRT2 * k + k * k);
  const b0 = k * k * n;
  return {
    b0,
    b1: 2 * b0,
    b2: b0,
    a1: 2 * (k * k - 1) * n,
    a2: (1 - Math.SQRT2 * k + k * k) * n,
  };
}

/** Running median over the last `window` valid samples; NaN in -> NaN out. */
export class OnlineMedianFilter {
  private buffer: number[] = [];

  private gap = 0;

  constructor(private readonly window = 5, private readonly resetAfterGap = 5) {
    if (window < 1) {
      throw new RangeError('The median window must be at least 1.');
    }
  }

  reset(): void {
    this.buffer = [];
    this.gap = 0;
  }

  update(value: number): number {
    if (!Number.isFinite(value)) {
      this.gap += 1;
      if (this.gap >= this.resetAfterGap) {
        this.buffer = [];
      }
      return Number.NaN;
    }
    this.gap = 0;
    this.buffer.push(value);
    if (this.buffer.length > this.window) {
      this.buffer.shift();
    }
    const sorted = [...this.buffer].sort((a, b) => a - b);
    const mid = sorted.length >> 1;
    return sorted.length % 2 === 1 ? sorted[mid] : (sorted[mid - 1] + sorted[mid]) / 2;
  }
}

/** 2nd-order causal Butterworth low-pass, one sample at a time. */
export class OnlineButterworthFilter {
  private readonly c: BiquadCoefficients;

  private z1 = 0;

  private z2 = 0;

  private primed = false;

  private gap = 0;

  constructor(cutoffHz: number, sampleHz: number, private readonly resetAfterGap = 5) {
    this.c = butterworthLowpass(cutoffHz, sampleHz);
  }

  reset(): void {
    this.primed = false;
    this.gap = 0;
  }

  update(value: number): number {
    if (!Number.isFinite(value)) {
      this.gap += 1;
      if (this.gap >= this.resetAfterGap) {
        this.primed = false;
      }
      return Number.NaN;
    }
    this.gap = 0;
    const { b0, b1, b2, a1, a2 } = this.c;
    if (!this.primed) {
      // Steady state for a constant input equal to `value` (DC gain is 1).
      this.z1 = (1 - b0) * value;
      this.z2 = (b2 - a2) * value;
      this.primed = true;
    }
    const y = b0 * value + this.z1;
    this.z1 = b1 * value - a1 * y + this.z2;
    this.z2 = b2 * value - a2 * y;
    return y;
  }
}

export type Smoothing = 'off' | 'light' | 'medium' | 'strong';

/** Low-pass cutoff of each smoothing level (Module 2's camera panel). */
export const SMOOTHING_CUTOFF_HZ: Record<Smoothing, number | null> = {
  off: null,
  light: 6,
  medium: 3,
  strong: 1.5,
};

export const SMOOTHING_LABELS: Record<Smoothing, string> = {
  off: 'Off',
  light: 'Light 6 Hz',
  medium: 'Medium 3 Hz',
  strong: 'Strong 1.5 Hz',
};

/** Median (5 frames) followed by the low-pass of the chosen level. */
export class DisplaySmoother {
  private readonly median = new OnlineMedianFilter(5);

  private readonly lowpass: OnlineButterworthFilter | null;

  constructor(readonly level: Smoothing, readonly sampleHz: number) {
    const cutoff = SMOOTHING_CUTOFF_HZ[level];
    this.lowpass = cutoff === null ? null : new OnlineButterworthFilter(Math.min(cutoff, sampleHz * 0.45), sampleHz);
  }

  reset(): void {
    this.median.reset();
    this.lowpass?.reset();
  }

  update(value: number): number {
    if (this.level === 'off') {
      return value;
    }
    const m = this.median.update(value);
    return this.lowpass === null ? m : this.lowpass.update(m);
  }
}
