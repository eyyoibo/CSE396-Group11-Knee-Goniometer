/**
 * Side-view leg used on the dashboard.
 * 0° is a straight leg. Flexion swings the shank and foot forward.
 * Negative angles are treated as 0° so the knee never bends backward.
 */

export interface Point {
  x: number;
  y: number;
}

export interface LegSegments {
  hip: Point;
  knee: Point;
  ankle: Point;
  toes: Point;
}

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

/** Flexion used to pose the leg, limited to a bent knee that still fits the drawing. */
export function poseFlexion(degrees: number, maxDeg = 150): number {
  if (!Number.isFinite(degrees)) {
    return 0;
  }
  return Math.min(maxDeg, Math.max(0, degrees));
}

/** Hip, knee, ankle and toes for a leg of the given pixel size. */
export function legSegments(size: number, flexionDeg: number, maxDeg = 150): LegSegments {
  const hip = { x: size / 2, y: size * 0.14 };
  const thigh = size * 0.34;
  const shank = size * 0.32;
  const foot = size * 0.12;
  const knee = { x: hip.x, y: hip.y + thigh };
  const rad = (poseFlexion(flexionDeg, maxDeg) * Math.PI) / 180;
  const ankle = {
    x: knee.x + shank * Math.sin(rad),
    y: knee.y + shank * Math.cos(rad),
  };
  const toes = {
    x: ankle.x + foot * Math.cos(rad),
    y: ankle.y - foot * Math.sin(rad),
  };
  return { hip, knee, ankle, toes };
}
