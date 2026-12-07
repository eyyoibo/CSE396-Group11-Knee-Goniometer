/**
 * @file DashboardScreen.test.tsx
 * @brief The dashboard shows live data from the mock ESP32.
 *
 * TelemetryProvider and MockEsp32Source run together; fake timers advance
 * the clock and the values on screen are checked.
 */

import { render, screen } from '@testing-library/react-native';
import React from 'react';

import { actAsync, advance, renderWithTelemetry } from '../../testing/renderWithTelemetry';
import { DashboardScreen } from '../DashboardScreen';

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
});

afterEach(() => {
  jest.useRealTimers();
});

describe('DashboardScreen', () => {
  it('shows placeholders and a hint while disconnected', async () => {
    await renderWithTelemetry(<DashboardScreen />);
    expect(screen.getByText('Left Knee')).toBeTruthy();
    expect(screen.getByText('Right Knee')).toBeTruthy();
    expect(screen.getAllByText('--.-°')).toHaveLength(2);
    expect(screen.getByText('Data Rate: 0 Hz (Target: 50 Hz)')).toBeTruthy();
    expect(screen.getByText(/Device not connected/)).toBeTruthy();
  });

  it('points to [S] when connected but not streaming', async () => {
    const { telemetry } = await renderWithTelemetry(<DashboardScreen />);
    await actAsync(() => telemetry().connect());
    expect(screen.getByText(/Stream paused/)).toBeTruthy();
  });

  it('shows angles, rate and loss after S', async () => {
    const { telemetry } = await renderWithTelemetry(<DashboardScreen />);
    await actAsync(() => telemetry().connect());
    await actAsync(() => telemetry().sendCommand('S'));
    // Motion profile: 4 s period, deepest point (~100°) at 2 s.
    await advance(2000);

    expect(screen.queryByText(/Stream paused|Device not connected/)).toBeNull();
    expect(screen.queryAllByText('--.-°')).toHaveLength(0);
    // A packet landing on the 1 s window edge makes the reading 49-50 Hz.
    expect(screen.getByText(/^Data Rate: (49|50) Hz \(Target: 50 Hz\)$/)).toBeTruthy();
    expect(screen.getByText('Packet Loss: 0.0%')).toBeTruthy();
    expect(telemetry().metrics.leftAngle).toBeGreaterThan(95);
    expect(telemetry().metrics.leftAngle).toBeLessThanOrEqual(100.5);
    expect(screen.getByTestId('live-chart-left').props.points).not.toBe('');
    expect(screen.getByTestId('live-chart-right').props.points).not.toBe('');
    const gap = Math.abs(
      Math.round(telemetry().metrics.leftAngle * 10) / 10
      - Math.round(telemetry().metrics.rightAngle * 10) / 10,
    );
    expect(screen.getByText(`${gap.toFixed(1)}°`)).toBeTruthy();
    expect(screen.getByText(/more bent|Equal/)).toBeTruthy();

    await actAsync(() => telemetry().sendCommand('P'));
    expect(screen.getByText('Session summary')).toBeTruthy();
    const leftCount = screen.getByTestId('summary-left-count').props.children as string;
    const rightCount = screen.getByTestId('summary-right-count').props.children as string;
    expect(leftCount).toContain('40°');
    expect(rightCount).toContain('40°');
    expect(leftCount).not.toContain('· 0');
    expect(rightCount).not.toContain('· 0');
  });

  it('Reset Range clears the min/max values', async () => {
    const { telemetry } = await renderWithTelemetry(<DashboardScreen />);
    await actAsync(() => telemetry().connect());
    await actAsync(() => telemetry().sendCommand('S'));
    await advance(1000);
    expect(screen.queryAllByText('--')).toHaveLength(0);

    await actAsync(() => telemetry().resetRange());
    // 3 rows (Min, Max, ROM) x 2 legs show as empty.
    expect(screen.getAllByText('--')).toHaveLength(6);
  });
});

describe('useTelemetry', () => {
  it('throws a clear error outside the provider', async () => {
    const spy = jest.spyOn(console, 'error').mockImplementation(() => {});
    await expect(render(<DashboardScreen />)).rejects.toThrow('TelemetryProvider');
    spy.mockRestore();
  });
});
