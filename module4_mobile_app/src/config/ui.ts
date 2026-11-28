/**
 * @file ui.ts
 * @brief UI refresh settings.
 *
 * Packets arrive at 50 Hz; redrawing the screen for every packet is
 * unnecessary and drains the phone. Incoming data is buffered and the
 * screen is refreshed every UI_REFRESH_MS.
 */

/** Screen refresh interval (ms). 100 ms = 10 frames per second. */
export const UI_REFRESH_MS = 100;

/** Sliding window used to compute the data rate (ms). */
export const RATE_WINDOW_MS = 1000;

/**
 * How long the Zero (Z) button must be held before the command is sent (ms).
 * Prevents accidental re-zeroing (docs/SCREENS.md).
 */
export const HOLD_TO_ZERO_MS = 1000;
