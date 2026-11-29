/**
 * @file AngleGauge.test.tsx
 * @brief Rendering tests for the angle gauge component.
 */

import { render, screen } from '@testing-library/react-native';
import React from 'react';

import { AngleGauge } from '../AngleGauge';

describe('AngleGauge', () => {
  it('shows the title, numeric value and range', async () => {
    await render(<AngleGauge angle={45.27} label="Left Knee" />);
    expect(screen.getByText('Left Knee')).toBeTruthy();
    expect(screen.getByText('45.3°')).toBeTruthy();
    expect(screen.getByText('0° - 150°')).toBeTruthy();
  });

  it('announces the angle in its accessibility label', async () => {
    await render(<AngleGauge angle={90} label="Right Knee" />);
    expect(screen.getByLabelText('Right Knee: 90.0 degrees')).toBeTruthy();
  });

  it('positions the needle by angle (75 degrees -> vertical, pointing up)', async () => {
    await render(<AngleGauge angle={75} size={240} />);
    const needle = screen.getByTestId('gauge-needle');
    const { x1, y1, x2, y2 } = needle.props;
    expect(Number(x2)).toBeCloseTo(Number(x1), 3);
    expect(Number(y2)).toBeLessThan(Number(y1));
  });

  it('shows an out-of-range value with a warning', async () => {
    await render(<AngleGauge angle={-5.5} />);
    expect(screen.getByText('-5.5°')).toBeTruthy();
    expect(screen.getByText('Out of range')).toBeTruthy();
  });

  it('shows the read-out in radians when asked (scale stays in degrees)', async () => {
    await render(<AngleGauge angle={90} label="Left Knee" unit="rad" />);
    expect(screen.getByText('1.571 rad')).toBeTruthy();
    expect(screen.getByText('0° - 150°')).toBeTruthy();
    expect(screen.getByLabelText('Left Knee: 1.571 radians')).toBeTruthy();
  });

  it('hides the needle and shows a placeholder for invalid data', async () => {
    await render(<AngleGauge angle={Number.NaN} />);
    expect(screen.getByText('--.-°')).toBeTruthy();
    expect(screen.queryByTestId('gauge-needle')).toBeNull();
  });
});
