/**
 * @file motion.ts
 * @brief Sahte ESP32 icin gercekci diz acisi hareket profili.
 *
 * Squat benzeri bir hareket uretir: diz duz konumdan (0 derece) yaklasik
 * 100 dereceye buker ve geri doner. Sol ve sag bacak hafif faz ve genlik
 * farkiyla hareket eder; olcum gurultusu eklenir.
 */

export interface MotionProfile {
  /** Bir tam squat dongusunun suresi (ms). */
  periodMs: number;
  /** En derin noktadaki diz fleksiyon acisi (derece). */
  maxFlexionDeg: number;
  /** Sag bacagin sol bacaga gore gecikmesi (ms). */
  rightLagMs: number;
  /** Sag bacak genlik orani (1 = ayni). */
  rightAmplitudeRatio: number;
  /** Olcum gurultusunun tepe degeri (derece). */
  noiseDeg: number;
}

export const DEFAULT_MOTION: MotionProfile = {
  periodMs: 4000,
  maxFlexionDeg: 100,
  rightLagMs: 120,
  rightAmplitudeRatio: 0.95,
  noiseDeg: 0.3,
};

/** 0..1 arasi yumusak (kosinus) squat egrisi: 0 = duz, 1 = en derin. */
function squatPhase(timeMs: number, periodMs: number): number {
  return (1 - Math.cos((2 * Math.PI * timeMs) / periodMs)) / 2;
}

/** Verilen andaki gercek (gurultusuz + gurultulu) sol/sag diz acilari. */
export function simulateKneeAngles(
  timeMs: number,
  profile: MotionProfile = DEFAULT_MOTION,
  random: () => number = Math.random,
): { left: number; right: number } {
  const noise = () => (random() * 2 - 1) * profile.noiseDeg;
  const left = profile.maxFlexionDeg * squatPhase(timeMs, profile.periodMs);
  const right = profile.maxFlexionDeg
    * profile.rightAmplitudeRatio
    * squatPhase(timeMs - profile.rightLagMs, profile.periodMs);
  return { left: left + noise(), right: right + noise() };
}
