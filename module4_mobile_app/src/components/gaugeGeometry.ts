/**
 * @file gaugeGeometry.ts
 * @brief Yarim daire kadranin geometri hesaplari (saf fonksiyonlar).
 *
 * Kadran soldan (en kucuk deger) baslar, ustten gecerek saga (en buyuk
 * deger) uzanan 180 derecelik bir yaydir. "Sweep", soldan itibaren
 * saat yonunde donulen acidir (0..180). SVG'de y ekseni asagi dogrudur.
 */

export const GAUGE_SWEEP_DEG = 180;

export interface Point {
  x: number;
  y: number;
}

/** Degeri [min, max] araligina sikistirip 0..180 sweep acisina cevirir. */
export function valueToSweep(value: number, min: number, max: number): number {
  if (!Number.isFinite(value) || max <= min) {
    return 0;
  }
  const clamped = Math.min(Math.max(value, min), max);
  return ((clamped - min) / (max - min)) * GAUGE_SWEEP_DEG;
}

/** Merkez ve yaricapa gore, verilen sweep acisindaki yay noktasi. */
export function pointOnArc(cx: number, cy: number, radius: number, sweepDeg: number): Point {
  const rad = (sweepDeg * Math.PI) / 180;
  return {
    x: cx - radius * Math.cos(rad),
    y: cy - radius * Math.sin(rad),
  };
}

/** Iki sweep acisi arasindaki yayin SVG path verisi. */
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

/** min..max arasinda step araliklarla deger listesi (uclar dahil). */
export function tickValues(min: number, max: number, step: number): number[] {
  const values: number[] = [];
  for (let v = min; v <= max + 1e-9; v += step) {
    values.push(Number(v.toFixed(6)));
  }
  return values;
}
