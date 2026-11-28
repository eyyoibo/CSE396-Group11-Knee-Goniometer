/**
 * @file settingsRestore.test.tsx
 * @brief Startup restore of the saved source/device, auto-connect, and
 *        persistence of the user's choices.
 */

import { act, render } from '@testing-library/react-native';
import React from 'react';

import { DataSourceKind } from '../../data/DataSource';
import { MockEsp32Source } from '../../data/MockEsp32Source';
import * as bluetooth from '../../services/BluetoothService';
import { requestBluetoothPermissions } from '../../services/permissions';
import { AppSettings } from '../../settings/settings';
import { MemorySessionStore } from '../../storage/SessionStore';
import { MemorySettingsStore } from '../../storage/SettingsStore';
import { FakeBluetoothSource } from '../../testing/FakeBluetoothSource';
import { TelemetryContextValue, TelemetryProvider, useTelemetry } from '../TelemetryContext';

jest.mock('react-native-bluetooth-classic', () => ({ __esModule: true, default: {} }));
jest.mock('../../services/BluetoothService', () => ({
  ...jest.requireActual('../../services/BluetoothService'),
  isBluetoothSupported: jest.fn(),
}));
jest.mock('../../services/permissions', () => ({ requestBluetoothPermissions: jest.fn() }));

const bt = bluetooth as jest.Mocked<typeof bluetooth>;
const permissions = requestBluetoothPermissions as jest.Mock;
const GONIO = { name: 'ESP32_GONIOMETER', address: '24:6F:28:AA:BB:CC' };

async function setup(saved: Partial<AppSettings>) {
  const fakeBt = new FakeBluetoothSource();
  const settingsStore = new MemorySettingsStore(saved);
  const createSource = (kind: DataSourceKind) => (kind === 'bluetooth'
    ? fakeBt
    : new MockEsp32Source({ connectDelayMs: 0 }));
  const ref: { current: TelemetryContextValue | null } = { current: null };
  const Probe = () => {
    ref.current = useTelemetry();
    return null;
  };
  await render(
    <TelemetryProvider
      createSource={createSource}
      sessionStore={new MemorySessionStore()}
      settingsStore={settingsStore}
    >
      <Probe />
    </TelemetryProvider>,
  );
  await act(async () => {
    await jest.advanceTimersByTimeAsync(0);
  });
  return { fakeBt, settingsStore, ctx: () => ref.current! };
}

beforeEach(() => {
  jest.useFakeTimers();
  bt.isBluetoothSupported.mockReturnValue(true);
  permissions.mockResolvedValue({ canConnect: true, canScan: true });
});

afterEach(() => {
  jest.useRealTimers();
  jest.clearAllMocks();
});

describe('startup restore', () => {
  it('starts in simulation with default settings', async () => {
    const { ctx, fakeBt } = await setup({});
    expect(ctx().sourceKind).toBe('mock');
    expect(ctx().settings.angleUnit).toBe('deg');
    expect(fakeBt.state).toBe('DISCONNECTED');
  });

  it('restores Bluetooth and the last device without connecting', async () => {
    const { ctx, fakeBt } = await setup({ lastSourceKind: 'bluetooth', lastDevice: GONIO });
    expect(ctx().sourceKind).toBe('bluetooth');
    expect(ctx().selectedDevice).toEqual(GONIO);
    expect(fakeBt.target).toBe(GONIO.address);
    expect(ctx().connectionState).toBe('DISCONNECTED');
    expect(permissions).not.toHaveBeenCalled();
  });

  it('auto-connects to the last device when enabled', async () => {
    const { ctx } = await setup({ lastSourceKind: 'bluetooth', lastDevice: GONIO, autoConnect: true });
    expect(permissions).toHaveBeenCalled();
    expect(ctx().connectionState).toBe('CONNECTED');
  });

  it('skips auto-connect when the permission is denied', async () => {
    permissions.mockResolvedValue({ canConnect: false, canScan: false });
    const { ctx } = await setup({ lastSourceKind: 'bluetooth', lastDevice: GONIO, autoConnect: true });
    expect(ctx().connectionState).toBe('DISCONNECTED');
  });

  it('stays disconnected if the auto-connect attempt fails', async () => {
    const fakeError = new Error('device off');
    const original = FakeBluetoothSource.prototype.connect;
    jest.spyOn(FakeBluetoothSource.prototype, 'connect').mockImplementationOnce(async function failing(
      this: FakeBluetoothSource,
    ) {
      this.failNextConnect = fakeError;
      return original.call(this);
    });
    const { ctx } = await setup({ lastSourceKind: 'bluetooth', lastDevice: GONIO, autoConnect: true });
    expect(ctx().connectionState).toBe('DISCONNECTED');
  });

  it('stays in simulation in Expo Go even if Bluetooth was saved', async () => {
    bt.isBluetoothSupported.mockReturnValue(false);
    const { ctx } = await setup({ lastSourceKind: 'bluetooth', lastDevice: GONIO, autoConnect: true });
    expect(ctx().sourceKind).toBe('mock');
    expect(ctx().connectionState).toBe('DISCONNECTED');
  });
});

describe('persisting choices', () => {
  it('saves the chosen source, device and unit', async () => {
    const { ctx, settingsStore } = await setup({});
    await act(async () => {
      await ctx().selectSource('bluetooth');
    });
    await act(async () => {
      ctx().selectDevice(GONIO);
      ctx().updateSettings({ angleUnit: 'rad' });
    });
    expect(settingsStore.saved).toMatchObject({
      lastSourceKind: 'bluetooth',
      lastDevice: GONIO,
      angleUnit: 'rad',
    });
    expect(ctx().settings.angleUnit).toBe('rad');
  });
});
