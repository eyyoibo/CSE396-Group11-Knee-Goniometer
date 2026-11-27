/**
 * @file motion.test.ts
 * @brief Squat hareket profili testleri.
 */

import { DEFAULT_MOTION, simulateKneeAngles } from '../motion';

const noNoise = () => 0.5; // (0.5 * 2 - 1) = 0 -> gurultu yok

describe('simulateKneeAngles', () => {
  it('dongu basinda diz duzdur (0 derece)', () => {
    expect(simulateKneeAngles(0, DEFAULT_MOTION, noNoise).left).toBeCloseTo(0, 6);
  });

  it('yarim donguda en derin fleksiyona ulasir', () => {
    const { left } = simulateKneeAngles(DEFAULT_MOTION.periodMs / 2, DEFAULT_MOTION, noNoise);
    expect(left).toBeCloseTo(DEFAULT_MOTION.maxFlexionDeg, 6);
  });

  it('sag bacak gecikmeli ve daha kucuk genlikle hareket eder', () => {
    const t = DEFAULT_MOTION.periodMs / 2 + DEFAULT_MOTION.rightLagMs;
    const { right } = simulateKneeAngles(t, DEFAULT_MOTION, noNoise);
    expect(right).toBeCloseTo(DEFAULT_MOTION.maxFlexionDeg * DEFAULT_MOTION.rightAmplitudeRatio, 6);
  });

  it('gurultu belirtilen sinirlar icinde kalir', () => {
    const max = simulateKneeAngles(0, DEFAULT_MOTION, () => 1).left;
    const min = simulateKneeAngles(0, DEFAULT_MOTION, () => 0).left;
    expect(max).toBeCloseTo(DEFAULT_MOTION.noiseDeg, 6);
    expect(min).toBeCloseTo(-DEFAULT_MOTION.noiseDeg, 6);
  });
});
