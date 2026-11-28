/**
 * @file ControlScreen.test.tsx
 * @brief Control screen: connection, Z/S/P commands and session timer.
 *
 * Presses the buttons and checks that the mock ESP32 really starts and
 * stops streaming, zeroes on Z, and that the stopwatch counts correctly.
 */

import { fireEvent, screen } from '@testing-library/react-native';
import React from 'react';
import { Alert, AlertButton } from 'react-native';

import { actAsync, advance, renderWithTelemetry } from '../../testing/renderWithTelemetry';
import { ControlScreen } from '../ControlScreen';

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
});

afterEach(() => {
  jest.useRealTimers();
  jest.restoreAllMocks();
});

async function press(text: string) {
  await actAsync(() => {
    fireEvent.press(screen.getByText(text));
  });
}

function isDisabled(text: string): boolean {
  // Walk up from the button label to the nearest pressable ancestor.
  let node = screen.getByText(text).parent;
  while (node && node.props.accessibilityRole !== 'button') {
    node = node.parent;
  }
  return Boolean(node?.props.accessibilityState?.disabled);
}

async function connectAndStart() {
  await press('Connect');
  await press('[S] START MEASUREMENT');
}

describe('ControlScreen', () => {
  it('command buttons are disabled while disconnected', async () => {
    await renderWithTelemetry(<ControlScreen />);
    expect(screen.getByText('NOT CONNECTED')).toBeTruthy();
    expect(isDisabled('[Z] ZERO CALIBRATION')).toBe(true);
    expect(isDisabled('[S] START MEASUREMENT')).toBe(true);
    expect(isDisabled('[P] PAUSE MEASUREMENT')).toBe(true);
  });

  it('after Connect, S is enabled and P is disabled', async () => {
    const { telemetry } = await renderWithTelemetry(<ControlScreen />);
    await press('Connect');
    expect(telemetry().connectionState).toBe('CONNECTED');
    expect(screen.getByText('IDLE')).toBeTruthy();
    expect(screen.getByText('Disconnect')).toBeTruthy();
    expect(isDisabled('[S] START MEASUREMENT')).toBe(false);
    expect(isDisabled('[P] PAUSE MEASUREMENT')).toBe(true);
  });

  it('S starts streaming and the timer; P stops it; S resumes where it left off', async () => {
    const { telemetry, source } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    expect(source.isStreaming()).toBe(true);
    expect(screen.getByText('STREAMING (50 Hz)')).toBeTruthy();

    await advance(3000);
    expect(screen.getByText('00:03')).toBeTruthy();
    expect(telemetry().metrics.receivedPackets).toBeGreaterThanOrEqual(149);

    await press('[P] PAUSE MEASUREMENT');
    expect(source.isStreaming()).toBe(false);
    await advance(5000);
    expect(screen.getByText('00:03')).toBeTruthy();

    await press('[S] START MEASUREMENT');
    await advance(2000);
    expect(screen.getByText('00:05')).toBeTruthy();
  });

  it('Z asks for confirmation; Cancel does nothing, Set Zero zeroes the angle', async () => {
    const alertSpy = jest.spyOn(Alert, 'alert');
    const { telemetry } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    await advance(2000); // ~100° deepest point
    expect(telemetry().metrics.leftAngle).toBeGreaterThan(90);

    const buttonsOf = (call: number) => alertSpy.mock.calls[call][2] as AlertButton[];

    await press('[Z] ZERO CALIBRATION');
    expect(alertSpy).toHaveBeenCalledTimes(1);
    expect(buttonsOf(0).map((b) => b.text)).toEqual(['Cancel', 'Set Zero']);

    // Set Zero: the current posture becomes 0°, later packets arrive near 0.
    await press('[Z] ZERO CALIBRATION');
    await actAsync(() => buttonsOf(1)[1].onPress?.());
    await advance(100);
    expect(Math.abs(telemetry().metrics.leftAngle)).toBeLessThan(1);
    // Z also clears the old min/max range.
    expect(telemetry().metrics.leftRange!.max).toBeLessThan(1);
  });

  it('Disconnect stops the stream and timer; a new connection resets the timer', async () => {
    const { source } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    await advance(4000);
    await press('Disconnect');
    expect(source.getState()).toBe('DISCONNECTED');
    expect(screen.getByText('NOT CONNECTED')).toBeTruthy();
    expect(screen.getByText('00:04')).toBeTruthy();

    await press('Connect');
    await advance(100);
    expect(screen.getByText('00:00')).toBeTruthy();
  });

  it('shows an error when a command cannot be written', async () => {
    const alertSpy = jest.spyOn(Alert, 'alert');
    const { source } = await renderWithTelemetry(<ControlScreen />);
    await press('Connect');
    jest.spyOn(source, 'write').mockRejectedValueOnce(new Error('Socket closed'));

    await press('[S] START MEASUREMENT');
    expect(alertSpy).toHaveBeenCalledWith('Command failed (S)', 'Socket closed');
    expect(screen.getByText('IDLE')).toBeTruthy();
  });
});
