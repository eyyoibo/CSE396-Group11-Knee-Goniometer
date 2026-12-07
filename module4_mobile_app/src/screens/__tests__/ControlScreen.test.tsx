/**
 * @file ControlScreen.test.tsx
 * @brief Control screen: connection, Z/S/P commands and session timer.
 *
 * Presses the buttons and checks that the mock ESP32 really starts and
 * stops streaming, zeroes on Z, and that the stopwatch counts correctly.
 */

import { fireEvent, screen } from '@testing-library/react-native';
import React from 'react';
import { Alert } from 'react-native';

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

/** Presses the Zero button, holds it for `ms`, then releases it. */
async function holdZero(ms: number) {
  const label = screen.getByText('[Z] ZERO CALIBRATION');
  await actAsync(() => {
    fireEvent(label, 'pressIn');
  });
  await advance(ms);
  await actAsync(() => {
    fireEvent(label, 'pressOut');
  });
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

  it('shows the live left and right knee angles', async () => {
    await renderWithTelemetry(<ControlScreen />);
    expect(screen.getByLabelText('Left knee --')).toBeTruthy();
    expect(screen.getByLabelText('Right knee --')).toBeTruthy();

    await connectAndStart();
    await advance(1000);
    expect(screen.getByLabelText(/^Left knee \d+\.\d°$/)).toBeTruthy();
    expect(screen.getByLabelText(/^Right knee \d+\.\d°$/)).toBeTruthy();
  });

  it('S starts streaming and the timer; P stops it; S resumes where it left off', async () => {
    const { telemetry, source } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    expect(source.isStreaming()).toBe(true);
    expect(screen.getByText('STREAMING (50 Hz)')).toBeTruthy();

    await advance(3000);
    expect(screen.getByText('00:00:03')).toBeTruthy();
    expect(telemetry().metrics.receivedPackets).toBeGreaterThanOrEqual(149);

    await press('[P] PAUSE MEASUREMENT');
    expect(source.isStreaming()).toBe(false);
    await advance(5000);
    expect(screen.getByText('00:00:03')).toBeTruthy();

    await press('[S] START MEASUREMENT');
    await advance(2000);
    expect(screen.getByText('00:00:05')).toBeTruthy();
  });

  it('Z is not sent when released before 1 second', async () => {
    const { telemetry, source } = await renderWithTelemetry(<ControlScreen />);
    const writeSpy = jest.spyOn(source, 'write');
    await connectAndStart();
    writeSpy.mockClear();

    await holdZero(900);
    await advance(500);
    expect(writeSpy).not.toHaveBeenCalled();
    expect(telemetry().metrics.leftRange!.max).toBeGreaterThan(1);
  });

  it('holding Z for 1 second zeroes the angle and clears the range', async () => {
    const { telemetry } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    await advance(1000);
    expect(telemetry().metrics.leftAngle).toBeGreaterThan(40);

    // The hold ends at 2 s, the deepest (~100°, nearly still) point of the squat.
    // That posture becomes 0°, so the next packets arrive near 0.
    await holdZero(1000);
    await advance(100);
    expect(Math.abs(telemetry().metrics.leftAngle)).toBeLessThan(1);
    // Z also clears the old min/max range.
    expect(telemetry().metrics.leftRange!.max).toBeLessThan(1);
  });

  it('Z cannot be triggered while disconnected', async () => {
    const { source } = await renderWithTelemetry(<ControlScreen />);
    const writeSpy = jest.spyOn(source, 'write');
    expect(isDisabled('[Z] ZERO CALIBRATION')).toBe(true);
    await holdZero(1500);
    expect(writeSpy).not.toHaveBeenCalled();
  });

  it('screen-reader users can trigger Z through the longpress action', async () => {
    const { source } = await renderWithTelemetry(<ControlScreen />);
    await press('Connect');
    const writeSpy = jest.spyOn(source, 'write');
    await actAsync(() => {
      fireEvent(screen.getByLabelText('Zero calibration'), 'accessibilityAction', {
        nativeEvent: { actionName: 'longpress' },
      });
    });
    expect(writeSpy).toHaveBeenCalledWith(Uint8Array.of(0x5a));
  });

  it('Disconnect stops the stream and timer; a new connection resets the timer', async () => {
    const { source } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    await advance(4000);
    await press('Disconnect');
    expect(source.getState()).toBe('DISCONNECTED');
    expect(screen.getByText('NOT CONNECTED')).toBeTruthy();
    expect(screen.getByText('00:00:04')).toBeTruthy();

    await press('Connect');
    await advance(100);
    expect(screen.getByText('00:00:00')).toBeTruthy();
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

  it('shows the REC indicator and saves the session on End & Save', async () => {
    const alertSpy = jest.spyOn(Alert, 'alert');
    const { store } = await renderWithTelemetry(<ControlScreen />);
    await press('Connect');
    expect(isDisabled('END & SAVE SESSION')).toBe(true);

    await press('[S] START MEASUREMENT');
    await advance(1000);
    expect(screen.getByText(/^● REC\s+\d+ samples$/)).toBeTruthy();
    expect(isDisabled('END & SAVE SESSION')).toBe(false);

    await press('END & SAVE SESSION');
    const [title, message] = alertSpy.mock.calls[0];
    expect(title).toBe('Session saved');
    expect(message).toMatch(/^session_\d{8}_\d{6}\.csv\n\d+ samples\. See the History tab\.$/);
    expect(await store.list()).toHaveLength(1);
    expect(screen.queryByText(/REC/)).toBeNull();
    expect(screen.getByText('IDLE')).toBeTruthy();
  });
});
