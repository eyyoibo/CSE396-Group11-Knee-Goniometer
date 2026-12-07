/**
 * @file HistoryScreen.test.tsx
 * @brief History: list, detail with statistics and chart, CSV export, delete.
 */

import { act, fireEvent, screen } from '@testing-library/react-native';
import * as Sharing from 'expo-sharing';
import React from 'react';
import { Alert, AlertButton } from 'react-native';

import { cameraValue, toPolylinePoints } from '../../components/SessionChart';
import { SessionSample, SessionSummary } from '../../recording/types';
import { renderWithTelemetry } from '../../testing/renderWithTelemetry';
import { recordedPairs } from '../../recording/sessionStats';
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
    expect(screen.getByText('No saved sessions')).toBeTruthy();
    expect(screen.getByText(/Press Start on the Dashboard tab/)).toBeTruthy();
  });

  it('lists sessions newest first with duration, source and ROM', async () => {
    await setupWithSessions();
    const dates = screen.getAllByText(/^2026-11-2\d \d\d:\d\d$/).map((n) => n.props.children);
    expect(dates).toEqual(['2026-11-28 14:15', '2026-11-27 09:00']);
    expect(screen.getAllByText('00:01:05, ESP32_GONIOMETER')).toHaveLength(2);
    expect(screen.getAllByText('99.3°')).toHaveLength(2);
    expect(screen.getAllByText('0.0°')).toHaveLength(2);
  });

  it('opens a session with its statistics and chart', async () => {
    await setupWithSessions();
    await press('2026-11-28 14:15');

    expect(screen.getByText('ESP32_GONIOMETER, session_20261128_141500.csv')).toBeTruthy();
    expect(screen.getByText('99.8°')).toBeTruthy(); // left peak
    expect(screen.getByText('00:01:05 streaming, 200 samples, 3 lost packets')).toBeTruthy();
    await act(async () => {
      fireEvent(screen.getByLabelText('Knee angle over time chart'), 'layout', {
        nativeEvent: { layout: { width: 320, height: 220, x: 0, y: 0 } },
      });
    });
    expect(screen.getByTestId('chart-left').props.points).not.toBe('');
    expect(screen.queryByTestId('chart-camera')).toBeNull();
    expect(screen.queryByTestId('history-agreement')).toBeNull();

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
    await press('Delete session');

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

describe('camera agreement in History', () => {
  const CAMERA_SAMPLES: SessionSample[] = SAMPLES.map((s, i) => ({
    ...s,
    cameraSide: i % 2 === 0 ? 'left' : 'right',
    cameraAngle: (i % 2 === 0 ? s.leftAngle : s.rightAngle) + 2,
    cameraAnkle: 5,
    visibility: 0.9,
    validFlag: i % 10 === 0 ? 0 : 1,
  }));

  it('shows the stored agreement, the camera trace and the Bland-Altman plot', async () => {
    const rendered = await renderWithTelemetry(<HistoryScreen />);
    await rendered.store.save({
      ...summary('session_20261129_100000_P01_squat', new Date(2026, 10, 29, 10, 0)),
      subject: 'P01',
      task: 'squat',
      camera: {
        n: 180, mae: 2, rmse: 2.1, bias: 2, sd: 0.5, upperLoa: 2.98, lowerLoa: 1.02, peakFlexion: 99.7, peakDiscrepancy: 2.2,
      },
    }, CAMERA_SAMPLES);
    await act(async () => rendered.telemetry().notifyHistoryChanged());
    await flush();
    expect(screen.getByText('00:01:05, ESP32_GONIOMETER, P01, squat')).toBeTruthy();
    expect(screen.getByText('Camera RMSE 2.1°')).toBeTruthy();

    await press('2026-11-29 10:00');
    expect(screen.getByTestId('history-agreement')).toBeTruthy();
    expect(screen.getByText('+2.00°')).toBeTruthy();
    expect(screen.getByText('+1.0° … +3.0°')).toBeTruthy();
    await act(async () => {
      fireEvent(screen.getByLabelText('Knee angle over time chart'), 'layout', {
        nativeEvent: { layout: { width: 320, height: 220, x: 0, y: 0 } },
      });
    });
    expect(screen.getByTestId('chart-camera')).toBeTruthy();
    expect(screen.getByTestId('history-bland-altman')).toBeTruthy();
  });

  it('pairs each valid camera row with the encoder of the measured leg', () => {
    const rows: SessionSample[] = [
      { ...SAMPLES[0], leftAngle: 10, rightAngle: 20, cameraSide: 'left', cameraAngle: 12, validFlag: 1 },
      { ...SAMPLES[1], leftAngle: 10, rightAngle: 20, cameraSide: 'right', cameraAngle: 23, validFlag: 1 },
      { ...SAMPLES[2], leftAngle: 10, rightAngle: 20, cameraSide: 'left', cameraAngle: 50, validFlag: 0 },
      { ...SAMPLES[3], leftAngle: 10, rightAngle: 20, cameraSide: '', cameraAngle: 50, validFlag: 1 },
      { ...SAMPLES[4] },
    ];
    expect(recordedPairs(rows)).toEqual({ encoder: [10, 20], camera: [12, 23] });
    expect(cameraValue(rows[0])).toBe(12);
    expect(cameraValue(rows[2])).toBeNaN();
    expect(cameraValue(rows[4])).toBeNaN();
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
