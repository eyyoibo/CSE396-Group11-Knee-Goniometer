/**
 * @file gauge.ts
 * @brief Angle gauge range and color zones.
 *
 * The range is 0-150 degrees (matches issue #20 and docs/SCREENS.md).
 * The zone boundaries follow docs/SCREENS.md.
 */

export const GAUGE_MIN_DEG = 0;
export const GAUGE_MAX_DEG = 150;

/** Minor and major tick spacing on the dial (degrees). */
export const GAUGE_MINOR_TICK_DEG = 10;
export const GAUGE_MAJOR_TICK_DEG = 30;

export interface GaugeZone {
  from: number;
  to: number;
  color: string;
}

export const GAUGE_ZONES: readonly GaugeZone[] = [
  /** Red: hyperextension / terminal extension. */
  { from: 0, to: 30, color: '#C62828' },
  /** Green: normal functional range of motion. */
  { from: 30, to: 120, color: '#2E7D32' },
  /** Blue: deep flexion. */
  { from: 120, to: 150, color: '#1E88E5' },
];
