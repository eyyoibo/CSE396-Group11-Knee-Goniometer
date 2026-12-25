/**
 * @file filters.ts
 * @brief Smoothing levels of the camera angle on the screen.
 *
 * The display chain is the one Module 2's camera view uses: a running median
 * over 5 frames removes single-frame MediaPipe jumps, then a 2nd-order
 * Butterworth low-pass calms the jitter. The filters are libkg's
 * (core/src/filters.c) and run in LegTracker; MAE / RMSE use the raw angle by
 * default because the filters add delay.
 */

export type Smoothing = 'off' | 'light' | 'medium' | 'strong';

/** Low-pass cutoff of each smoothing level (Module 2's camera panel); 0 = no smoothing. */
export const SMOOTHING_CUTOFF_HZ: Record<Smoothing, number> = {
  off: 0,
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
