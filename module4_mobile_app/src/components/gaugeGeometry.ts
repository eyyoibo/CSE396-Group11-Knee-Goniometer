/**
 * @file gaugeGeometry.ts
 * @brief Geometry for the semicircular gauge (pure functions).
 *
 * The dial is a 180-degree arc that starts on the left (minimum value),
 * passes over the top and ends on the right (maximum value). "Sweep" is
 * the clockwise angle from the left (0..180). In SVG the y axis points down.
 */

export const GAUGE_SWEEP_DEG = 180;

export interface Point {
  x: number;
  y: number;
}

/** Clamps the value to [min, max] and maps it to a 0..180 sweep angle. */
export function valueToSweep(value: number, min: number, max: number): number {
  if (!Number.isFinite(value) || max <= min) {
    return 0;
  }
  const clamped = Math.min(Math.max(value, min), max);
  return ((clamped - min) / (max - min)) * GAUGE_SWEEP_DEG;
}

/** Point on the arc at the given sweep angle, for a center and radius. */
export function pointOnArc(cx: number, cy: number, radius: number, sweepDeg: number): Point {
  const rad = (sweepDeg * Math.PI) / 180;
  return {
    x: cx - radius * Math.cos(rad),
    y: cy - radius * Math.sin(rad),
  };
}

/** SVG path data for the arc between two sweep angles. */
export function arcPath(
  cx: number,
  cy: number,
  radius: number,
  fromSweep: number,
  toSweep: number,
): string {
  const start = pointOnArc(cx, cy, radius, fromSweep);
  const end = pointOnArc(cx, cy, radius, toSweep);
  const largeArc = toSweep - fromSweep > 180 ? 1 : 0;
  const fmt = (n: number) => Number(n.toFixed(3));
  return `M ${fmt(start.x)} ${fmt(start.y)} A ${radius} ${radius} 0 ${largeArc} 1 ${fmt(end.x)} ${fmt(end.y)}`;
}

/** Values from min to max in steps of `step` (both ends included). */
export function tickValues(min: number, max: number, step: number): number[] {
  const values: number[] = [];
  for (let v = min; v <= max + 1e-9; v += step) {
    values.push(Number(v.toFixed(6)));
  }
  return values;
}
