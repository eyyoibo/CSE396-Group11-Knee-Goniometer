/**
 * @file HistoryScreen.test.tsx
 * @brief History: list, detail with statistics and chart, CSV export, delete.
 */

import { act, fireEvent, screen } from '@testing-library/react-native';
import * as Sharing from 'expo-sharing';
import React from 'react';
import { Alert, AlertButton } from 'react-native';

import { toPolylinePoints } from '../../components/SessionChart';
import { SessionSample, SessionSummary } from '../../recording/types';
import { renderWithTelemetry } from '../../testing/renderWithTelemetry';
import { HistoryScreen } from '../HistoryScreen';

jest.mock('expo-sharing', () => ({
  isAvailableAsync: jest.fn(),
  shareAsync: jest.fn(),
}));

const sharing = Sharing as jest.Mocked<typeof Sharing>;

const SAMPLES: SessionSample[] = Array.from({ length: 200 }, (_, i) => ({
  timestampMs: i * 20,
  seq: i,
  leftCount: 0,
  rightCount: 0,
  leftAngle: 50 + 50 * Math.sin(i / 20),
  rightAngle: 40,
}));

const summary = (id: string, startedAt: Date): SessionSummary => ({
  id,
  fileName: `${id}.csv`,
  startedAt: startedAt.getTime(),
  durationMs: 65_000,
  sampleCount: SAMPLES.length,
  sourceKind: 'bluetooth',
  deviceName: 'ESP32_GONIOMETER',
  left: { min: 0.5, max: 99.75, mean: 50, rom: 99.25 },
  right: { min: 40, max: 40, mean: 40, rom: 0 },
  lostPackets: 3,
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

async function setupWithSessions() {
  const rendered = await renderWithTelemetry(<HistoryScreen />);
  await rendered.store.save(summary('session_20261127_090000', new Date(2026, 10, 27, 9, 0)), SAMPLES);
  await rendered.store.save(summary('session_20261128_141500', new Date(2026, 10, 28, 14, 15)), SAMPLES);
  await act(async () => rendered.telemetry().notifyHistoryChanged());
  await flush();
  return rendered;
}

beforeEach(() => {
  jest.useFakeTimers();
  sharing.isAvailableAsync.mockResolvedValue(true);
  sharing.shareAsync.mockResolvedValue();
});

afterEach(() => {
  jest.useRealTimers();
  jest.restoreAllMocks();
  jest.clearAllMocks();
});

describe('HistoryScreen', () => {
  it('explains how to record when there are no sessions', async () => {
    await renderWithTelemetry(<HistoryScreen />);
    await flush();
    expect(screen.getByText(/No saved sessions yet/)).toBeTruthy();
  });

  it('lists sessions newest first with duration, source and ROM', async () => {
    await setupWithSessions();
    const dates = screen.getAllByText(/^2026-11-2\d \d\d:\d\d$/).map((n) => n.props.children);
    expect(dates).toEqual(['2026-11-28 14:15', '2026-11-27 09:00']);
    expect(screen.getAllByText('00:01:05  ·  ESP32_GONIOMETER')).toHaveLength(2);
    expect(screen.getAllByText('L 99.3°  R 0.0°')).toHaveLength(2);
  });

  it('opens a session with its statistics and chart', async () => {
    await setupWithSessions();
    await press('2026-11-28 14:15');

    expect(screen.getByText('session_20261128_141500.csv')).toBeTruthy();
    expect(screen.getByText('99.8°')).toBeTruthy(); // left peak
    expect(screen.getByText(/200 samples\s+·\s+3 lost packets/)).toBeTruthy();
    expect(screen.getByTestId('chart-left').props.points).not.toBe('');

    await press('‹ Sessions');
    expect(screen.getByText('2026-11-27 09:00')).toBeTruthy();
  });

  it('exports the CSV file through the share sheet', async () => {
    const { store } = await setupWithSessions();
    await press('2026-11-28 14:15');
    await press('Export CSV');

    expect(sharing.shareAsync).toHaveBeenCalledWith(
      store.fileUri('session_20261128_141500'),
      expect.objectContaining({ mimeType: 'text/csv' }),
    );
  });

  it('shows an error when sharing is unavailable', async () => {
    sharing.isAvailableAsync.mockResolvedValue(false);
    await setupWithSessions();
    await press('2026-11-28 14:15');
    await press('Export CSV');
    expect(screen.getByText('Sharing is not available on this device.')).toBeTruthy();
  });

  it('deletes a session after confirmation', async () => {
    const alertSpy = jest.spyOn(Alert, 'alert');
    const { store } = await setupWithSessions();
    await press('2026-11-28 14:15');
    await press('Delete Session');

    const buttons = alertSpy.mock.calls[0][2] as AlertButton[];
    expect(buttons.map((b) => b.text)).toEqual(['Cancel', 'Delete']);
    await act(async () => {
      await buttons[1].onPress?.();
    });
    await flush();

    expect((await store.list()).map((s) => s.id)).toEqual(['session_20261127_090000']);
    expect(screen.queryByText('2026-11-28 14:15')).toBeNull();
  });
});

describe('toPolylinePoints', () => {
  const box = { x: 0, y: 0, width: 100, height: 150 };

  it('maps time to x and 0-150 degrees to y (top = 150)', () => {
    const points = [{ timestampMs: 500, value: 0 }, { timestampMs: 1500, value: 150 }];
    expect(toPolylinePoints(points, 500, 1000, box)).toBe('0.0,150.0 100.0,0.0');
  });

  it('clamps values outside the scale', () => {
    expect(toPolylinePoints([{ timestampMs: 0, value: -20 }], 0, 1000, box)).toBe('0.0,150.0');
  });
});
