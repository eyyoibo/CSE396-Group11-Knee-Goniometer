/**
 * @file SettingsScreen.test.tsx
 * @brief Settings: auto-connect, forget device, angle unit, storage, about.
 */

import { act, fireEvent, screen } from '@testing-library/react-native';
import React from 'react';
import { Alert, AlertButton } from 'react-native';

import { SessionSample, SessionSummary } from '../../recording/types';
import { renderWithTelemetry } from '../../testing/renderWithTelemetry';
import { DashboardScreen } from '../DashboardScreen';
import { SettingsScreen } from '../SettingsScreen';

const GONIO = { name: 'ESP32_GONIOMETER', address: '24:6F:28:AA:BB:CC' };

const SAMPLES: SessionSample[] = [
  { timestampMs: 0, seq: 0, leftCount: 0, rightCount: 0, leftAngle: 0, rightAngle: 0 },
];

const summary = (id: string): SessionSummary => ({
  id,
  fileName: `${id}.csv`,
  startedAt: 0,
  durationMs: 1000,
  sampleCount: 1,
  sourceKind: 'mock',
  deviceName: 'Simulation',
  left: null,
  right: null,
  lostPackets: 0,
  truncated: false,
});

async function flush() {
  await act(async () => {
    await jest.advanceTimersByTimeAsync(0);
  });
}

async function press(text: string) {
  await act(async () => {
    fireEvent.press(screen.getByText(text));
  });
  await flush();
}

beforeEach(() => {
  jest.useFakeTimers();
});

afterEach(() => {
  jest.useRealTimers();
  jest.restoreAllMocks();
});

describe('SettingsScreen', () => {
  it('toggles auto-connect and saves it', async () => {
    const { settingsStore } = await renderWithTelemetry(<SettingsScreen />);
    await act(async () => {
      fireEvent(screen.getByLabelText('Auto-connect on launch'), 'valueChange', true);
    });
    expect(settingsStore.saved.autoConnect).toBe(true);
  });

  it('shows and forgets the last device (auto-connect turns off)', async () => {
    const { settingsStore } = await renderWithTelemetry(
      <SettingsScreen />,
      {},
      { lastDevice: GONIO, autoConnect: true },
    );
    expect(screen.getByText('ESP32_GONIOMETER (24:6F:28:AA:BB:CC)')).toBeTruthy();

    await press('Forget Device');
    expect(screen.getByText(/None\. Choose one/)).toBeTruthy();
    expect(settingsStore.saved).toMatchObject({ lastDevice: null, autoConnect: false });
  });

  it('switches the angle unit for numeric read-outs', async () => {
    const { settingsStore } = await renderWithTelemetry(
      <>
        <SettingsScreen />
        <DashboardScreen />
      </>,
    );
    await press('Radians (rad)');
    expect(settingsStore.saved.angleUnit).toBe('rad');
    // Dashboard gauges now show the radian placeholder.
    expect(screen.getAllByText('--.--- rad')).toHaveLength(2);
  });

  it('shows storage usage and deletes all sessions after confirmation', async () => {
    const alertSpy = jest.spyOn(Alert, 'alert');
    const { store, telemetry } = await renderWithTelemetry(<SettingsScreen />);
    await store.save(summary('session_20261130_101500'), SAMPLES);
    await store.save(summary('session_20261130_113000'), SAMPLES);
    await act(async () => telemetry().notifyHistoryChanged());
    await flush();
    expect(screen.getByText(/^2 saved sessions\s+·\s+\d+ B$/)).toBeTruthy();

    await press('Delete All Sessions');
    const buttons = alertSpy.mock.calls[0][2] as AlertButton[];
    expect(buttons.map((b) => b.text)).toEqual(['Cancel', 'Delete All']);
    await act(async () => {
      await buttons[1].onPress?.();
    });
    await flush();

    expect(await store.list()).toEqual([]);
    expect(screen.getByText(/^0 saved sessions/)).toBeTruthy();
  });

  it('shows protocol and project information', async () => {
    await renderWithTelemetry(<SettingsScreen />);
    expect(screen.getByText('ESP32_GONIOMETER')).toBeTruthy();
    expect(screen.getByText('28 bytes, CRC-16, 50 Hz')).toBeTruthy();
    expect(screen.getByText('5000 PPR × 4 = 0.018°/count')).toBeTruthy();
    expect(screen.getByText('Gebze Technical University')).toBeTruthy();
  });
});
