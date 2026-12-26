/**
 * @file BoardRecordingsPanel.test.tsx
 * @brief "Recordings on the device" as the user sees it, on the simulated board.
 */

import { act, fireEvent, screen } from '@testing-library/react-native';
import React from 'react';

import { MemoryBoardFiles } from '../../board/BoardFiles';
import { MockEsp32Options } from '../../data/MockEsp32Source';
import { actAsync, advance, renderWithTelemetry } from '../../testing/renderWithTelemetry';
import { BoardRecordingsPanel } from '../device/BoardRecordingsPanel';

beforeEach(() => {
  jest.useFakeTimers({ now: new Date(2026, 11, 25, 12, 0, 0) });
});

afterEach(() => {
  jest.clearAllTimers();
  jest.useRealTimers();
});

async function pressId(id: string) {
  await act(async () => {
    fireEvent.press(screen.getByTestId(id));
  });
  await advance(400);
}

async function open(options: MockEsp32Options = {}) {
  const files = new MemoryBoardFiles();
  const r = await renderWithTelemetry(<BoardRecordingsPanel files={files} />, options);
  await actAsync(() => r.telemetry().connect());
  await advance(1000);
  return { ...r, files };
}

async function record(ms: number) {
  await pressId('board-record');
  await advance(ms);
  await pressId('board-record');
}

describe('BoardRecordingsPanel', () => {
  it('records, fetches, saves and lets the device delete', async () => {
    const r = await open();
    expect(screen.getByText('No recordings on the device.')).toBeTruthy();
    expect(screen.getByTestId('board-memory')).toHaveTextContent('Memory free96.0 KB of 96.0 KB');
    await pressId('board-record');
    expect(screen.getByText('Recording now')).toBeTruthy();
    expect(screen.queryByTestId('board-fetch-1')).toBeNull();
    await advance(5000);
    await pressId('board-record');
    expect(screen.getByText('2026-12-25 12:00')).toBeTruthy();
    expect(screen.getByText(/^No\. 1, 00:00:05, 2\d\d samples$/)).toBeTruthy();

    const before = r.telemetry().historyVersion;
    await pressId('board-fetch-1');
    await advance(3000);
    expect(screen.getByTestId('board-message')).toHaveTextContent('Saved in the History. Checked, and deleted from the device.');
    expect(screen.getByText('No recordings on the device.')).toBeTruthy();
    expect(r.telemetry().historyVersion).toBeGreaterThan(before);
    expect(await r.store.list()).toHaveLength(1);
  });

  it('keeps a recording on the device if wanted and deletes it later', async () => {
    const r = await open();
    await act(async () => r.telemetry().updateSettings({ profileId: 'b7c1', subject: 'SUBJ-01' }));
    await record(3000);
    await act(async () => {
      fireEvent(screen.getByLabelText('Keep on the device'), 'valueChange', true);
    });
    await pressId('board-fetch-1');
    await advance(3000);
    expect(screen.getByTestId('board-message')).toHaveTextContent('Saved in the History. It is also still on the device.');
    expect(screen.getByText(/saved on this phone/)).toBeTruthy();
    expect(screen.queryByTestId('board-fetch-1')).toBeNull();
    expect((await r.store.list())[0]).toMatchObject({ subject: 'SUBJ-01', profileId: 'b7c1' });
    await pressId('board-delete-1');
    await advance(1000);
    expect(screen.getByText('No recordings on the device.')).toBeTruthy();
    expect(await r.store.list()).toHaveLength(1);
  });

  it('resumes after a lost connection', async () => {
    const r = await open();
    await record(60000);
    await act(async () => {
      fireEvent.press(screen.getByTestId('board-fetch-1'));
    });
    await advance(150);
    expect(screen.getByTestId('board-progress')).toHaveTextContent(/^[12] of \d parts$/);
    await actAsync(() => r.telemetry().disconnect());
    await advance(100);
    expect(screen.getByTestId('board-message')).toHaveTextContent(/connection to the device was lost.*goes on where it stopped/);
    expect(screen.getByText('Connect first to see the recordings.')).toBeTruthy();
    expect(await r.store.list()).toHaveLength(0);

    await actAsync(() => r.telemetry().connect());
    await advance(1000);
    expect(screen.getByTestId('board-message')).toHaveTextContent(/goes on where it stopped/);
    await pressId('board-fetch-1');
    await advance(3000);
    expect(screen.getByTestId('board-message')).toHaveTextContent(/deleted from the device/);
    expect(await r.store.list()).toHaveLength(1);
  });

  it('explains old firmware, once', async () => {
    const r = await open({ recordsItself: false });
    const write = jest.spyOn(r.source, 'write');
    expect(screen.getByText('Asking the device…')).toBeTruthy();
    await advance(7000);
    expect(screen.getByTestId('board-message')).toHaveTextContent(/firmware cannot record on its own yet/);
    expect(screen.queryByTestId('board-record')).toBeNull();
    write.mockClear();
    await advance(20000);
    expect(write).not.toHaveBeenCalled(); // it does not go on asking
    expect(screen.getByTestId('board-retry')).toBeEnabled();
  });

  it('says when the memory is full', async () => {
    await open();
    await pressId('board-record');
    await advance(12 * 60 * 1000);
    await act(async () => {
      fireEvent.press(screen.getByText('Refresh'));
    });
    await advance(500);
    expect(screen.getByTestId('board-full')).toHaveTextContent(/memory of the device is full.*nothing is overwritten/);
    expect(screen.getByText('Ended because the memory was full.')).toBeTruthy();
    expect(screen.getByTestId('board-record')).toBeDisabled();
  });
});
