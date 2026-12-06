/**
 * @file AngleGauge.test.tsx
 * @brief The dashboard figure is a leg, and flexion does not go below 0°.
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

  it('keeps the lower leg straight at 0 degrees', async () => {
    await render(<AngleGauge angle={0} size={240} />);
    expect(screen.getByTestId('leg-lower').props.accessibilityLabel).toContain('rotate(0');
  });

  it('bends the lower leg at 90 degrees', async () => {
    await render(<AngleGauge angle={90} size={240} />);
    expect(screen.getByTestId('leg-lower').props.accessibilityLabel).toContain('rotate(90');
  });

  it('shows 0 degrees instead of a negative angle and keeps the leg straight', async () => {
    await render(<AngleGauge angle={-5.5} size={240} />);
    expect(screen.getByText('0.0°')).toBeTruthy();
    expect(screen.queryByText('Out of range')).toBeNull();
    expect(screen.getByTestId('leg-lower').props.accessibilityLabel).toContain('rotate(0');
  });

  it('shows the read-out in radians when asked', async () => {
    await render(<AngleGauge angle={90} label="Left Knee" unit="rad" />);
    expect(screen.getByText('1.571 rad')).toBeTruthy();
    expect(screen.getByText('0° - 150°')).toBeTruthy();
    expect(screen.getByLabelText('Left Knee: 1.571 radians')).toBeTruthy();
  });

  it('shows a placeholder when there is no angle yet', async () => {
    await render(<AngleGauge angle={Number.NaN} />);
    expect(screen.getByText('--.-°')).toBeTruthy();
    expect(screen.getByTestId('leg-lower')).toBeTruthy();
  });
});
