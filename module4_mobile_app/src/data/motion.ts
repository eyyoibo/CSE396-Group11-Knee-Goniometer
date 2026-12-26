/**
 * @file motion.ts
 * @brief Realistic knee-angle motion profile for the mock ESP32.
 *
 * Produces a squat-like movement: the knee bends from straight (0 degrees)
 * to about 100 degrees and back. The left and right legs move with a small
 * phase and amplitude difference, and measurement noise is added.
 */

export interface MotionProfile {
  /** Duration of one full squat cycle (ms). */
  periodMs: number;
  /** Knee flexion angle at the deepest point (degrees). */
  maxFlexionDeg: number;
  /** Delay of the right leg relative to the left leg (ms). */
  rightLagMs: number;
  /** Right-leg amplitude ratio (1 = same as left). */
  rightAmplitudeRatio: number;
  /** Peak measurement noise (degrees). */
  noiseDeg: number;
}

export const DEFAULT_MOTION: MotionProfile = {
  periodMs: 4000,
  maxFlexionDeg: 100,
  rightLagMs: 120,
  rightAmplitudeRatio: 0.95,
  noiseDeg: 0.3,
};

/** Smooth (cosine) squat curve in 0..1: 0 = straight, 1 = deepest. */
function squatPhase(timeMs: number, periodMs: number): number {
  return (1 - Math.cos((2 * Math.PI * timeMs) / periodMs)) / 2;
}

/**
 * Left/right knee angles (true curve plus noise) at the given time. Each leg
 * stops at `standFromMs`, a time at which the squat ends.
 */
export function simulateKneeAngles(
  timeMs: number,
  profile: MotionProfile = DEFAULT_MOTION,
  random: () => number = Math.random,
  standFromMs = Number.POSITIVE_INFINITY,
): { left: number; right: number } {
  const noise = () => (random() * 2 - 1) * profile.noiseDeg;
  const left = profile.maxFlexionDeg * squatPhase(Math.min(timeMs, standFromMs), profile.periodMs);
  const right = profile.maxFlexionDeg
    * profile.rightAmplitudeRatio
    * squatPhase(Math.min(timeMs - profile.rightLagMs, standFromMs), profile.periodMs);
  return { left: left + noise(), right: right + noise() };
}
