/**
 * @file motion.test.ts
 * @brief Squat motion profile tests.
 */

import { DEFAULT_MOTION, simulateKneeAngles } from '../motion';

const noNoise = () => 0.5; // (0.5 * 2 - 1) = 0 -> no noise

describe('simulateKneeAngles', () => {
  it('the knee is straight at the start of the cycle (0 degrees)', () => {
    expect(simulateKneeAngles(0, DEFAULT_MOTION, noNoise).left).toBeCloseTo(0, 6);
  });

  it('reaches maximum flexion at half cycle', () => {
    const { left } = simulateKneeAngles(DEFAULT_MOTION.periodMs / 2, DEFAULT_MOTION, noNoise);
    expect(left).toBeCloseTo(DEFAULT_MOTION.maxFlexionDeg, 6);
  });

  it('the right leg lags and moves with a smaller amplitude', () => {
    const t = DEFAULT_MOTION.periodMs / 2 + DEFAULT_MOTION.rightLagMs;
    const { right } = simulateKneeAngles(t, DEFAULT_MOTION, noNoise);
    expect(right).toBeCloseTo(DEFAULT_MOTION.maxFlexionDeg * DEFAULT_MOTION.rightAmplitudeRatio, 6);
  });

  it('noise stays within the configured bounds', () => {
    const max = simulateKneeAngles(0, DEFAULT_MOTION, () => 1).left;
    const min = simulateKneeAngles(0, DEFAULT_MOTION, () => 0).left;
    expect(max).toBeCloseTo(DEFAULT_MOTION.noiseDeg, 6);
    expect(min).toBeCloseTo(-DEFAULT_MOTION.noiseDeg, 6);
  });
});
