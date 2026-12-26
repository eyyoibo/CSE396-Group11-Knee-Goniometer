/**
 * @file legGeometry.ts
 * @brief Angles as they are shown: 0° is a straight leg, a negative angle is shown as 0°.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

/** Degrees shown on screen. Invalid values stay invalid. Negatives become 0. */
export function displayedFlexion(degrees: number): number {
  if (!Number.isFinite(degrees)) {
    return degrees;
  }
  return Math.max(0, degrees);
}

export interface LegReadout {
  min: number;
  max: number;
  mean: number;
  rom: number;
}

/**
 * Min, max, mean and ROM as shown in History.
 * A negative raw minimum must not make the ROM look larger than the bend.
 */
export function displayedLegSummary(leg: LegReadout): LegReadout {
  const min = displayedFlexion(leg.min);
  const max = displayedFlexion(leg.max);
  return {
    min,
    max,
    mean: displayedFlexion(leg.mean),
    rom: max - min,
  };
}

