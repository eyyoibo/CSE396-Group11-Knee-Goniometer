/**
 * @file ConnectionPanel.test.tsx
 * @brief Connect tab connection panel: source selection, permissions, device list, connecting.
 *
 * The Bluetooth service and permission helpers are mocked; the provider gets
 * a FakeBluetoothSource for 'bluetooth' and a quiet mock ESP32 for 'mock'.
 */

import { act, fireEvent, render, screen } from '@testing-library/react-native';
import React from 'react';

import { DataSourceKind } from '../../data/DataSource';
import { MockEsp32Source } from '../../data/MockEsp32Source';
import * as bluetooth from '../../services/BluetoothService';
import { requestBluetoothPermissions } from '../../services/permissions';
import { TelemetryContextValue, TelemetryProvider, useTelemetry } from '../../state/TelemetryContext';
import { MemorySessionStore } from '../../storage/SessionStore';
import { MemorySettingsStore } from '../../storage/SettingsStore';
import { FakeBluetoothSource } from '../../testing/FakeBluetoothSource';
import { ConnectionPanel } from '../device/ConnectionPanel';

jest.mock('react-native-bluetooth-classic', () => ({ __esModule: true, default: {} }));
jest.mock('../../services/BluetoothService', () => ({
  ...jest.requireActual('../../services/BluetoothService'),
  isBluetoothSupported: jest.fn(),
  isBluetoothEnabled: jest.fn(),
  requestBluetoothEnabled: jest.fn(),
  listBondedDevices: jest.fn(),
  discoverDevices: jest.fn(),
  cancelDiscovery: jest.fn(),
}));
jest.mock('../../services/permissions', () => ({
  ...jest.requireActual('../../services/permissions'),
  requestBluetoothPermissions: jest.fn(),
}));

const bt = bluetooth as jest.Mocked<typeof bluetooth>;
const permissions = requestBluetoothPermissions as jest.Mock;

const GONIO = { name: 'ESP32_GONIOMETER', address: '24:6F:28:AA:BB:CC', bonded: true, rssi: null };
const PHONE = { name: 'Headphones', address: '11:11:11:11:11:11', bonded: true, rssi: null };

let fakeBt: FakeBluetoothSource;

async function flush() {
  await act(async () => {
    await jest.advanceTimersByTimeAsync(0);
  });
}

async function press(element: Parameters<typeof fireEvent.press>[0]) {
  await act(async () => {
    fireEvent.press(element);
  });
  await flush();
}

async function setup() {
  fakeBt = new FakeBluetoothSource();
  const createSource = (kind: DataSourceKind) => (kind === 'bluetooth'
    ? fakeBt
    : new MockEsp32Source({ connectDelayMs: 0, random: () => 0.5 }));
  const ref: { current: TelemetryContextValue | null } = { current: null };
  const Probe = () => {
    ref.current = useTelemetry();
    return null;
  };
  await render(
    <TelemetryProvider
      createSource={createSource}
      sessionStore={new MemorySessionStore()}
      settingsStore={new MemorySettingsStore()}
    >
      <ConnectionPanel />
      <Probe />
    </TelemetryProvider>,
  );
  return { ctx: () => ref.current! };
}

/** Walks up from a label to its pressable (button or segment) and reads the disabled state. */
function isDisabled(label: string): boolean {
  let node = screen.getByText(label).parent;
  while (node && !['button', 'tab'].includes(node.props.accessibilityRole)) {
    node = node.parent;
  }
  return Boolean(node?.props.accessibilityState?.disabled);
}

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
  bt.isBluetoothSupported.mockReturnValue(true);
  bt.isBluetoothEnabled.mockResolvedValue(true);
  bt.requestBluetoothEnabled.mockResolvedValue(true);
  bt.listBondedDevices.mockResolvedValue([GONIO, PHONE]);
  bt.discoverDevices.mockResolvedValue([]);
  bt.cancelDiscovery.mockResolvedValue();
  permissions.mockResolvedValue({ canConnect: true, canScan: true });
});

afterEach(() => {
  jest.useRealTimers();
  jest.clearAllMocks();
});

describe('ConnectionPanel', () => {
  it('starts in simulation mode and connects to the mock ESP32', async () => {
    const { ctx } = await setup();
    expect(screen.getByText('Disconnected')).toBeTruthy();
    expect(permissions).not.toHaveBeenCalled();

    await press(screen.getByText('Connect to the simulator'));
    expect(ctx().connectionState).toBe('CONNECTED');
    expect(screen.getByText('Connected to the simulator')).toBeTruthy();
  });

  it('disables Bluetooth without the native module and explains why', async () => {
    bt.isBluetoothSupported.mockReturnValue(false);
    await setup();
    expect(screen.getByText(/needs the development build/)).toBeTruthy();
    expect(isDisabled('Bluetooth')).toBe(true);
  });

  it('switching to Bluetooth asks for permissions and lists paired devices', async () => {
    const { ctx } = await setup();
    await press(screen.getByText('Bluetooth'));

    expect(ctx().sourceKind).toBe('bluetooth');
    expect(permissions).toHaveBeenCalledTimes(1);
    expect(screen.getByText('ESP32_GONIOMETER')).toBeTruthy();
    expect(screen.getByText('Goniometer')).toBeTruthy();
    expect(screen.getByText('Headphones')).toBeTruthy();
    // Nothing selected yet, so the main button cannot connect.
    expect(screen.getByText('Connect to no device')).toBeTruthy();
    expect(isDisabled('Connect to no device')).toBe(true);
  });

  it('tapping a device selects it and connects', async () => {
    const { ctx } = await setup();
    await press(screen.getByText('Bluetooth'));
    await press(screen.getByText('ESP32_GONIOMETER'));

    expect(fakeBt.target).toBe(GONIO.address);
    expect(ctx().selectedDevice).toEqual({ name: GONIO.name, address: GONIO.address });
    expect(ctx().connectionState).toBe('CONNECTED');
    expect(screen.getByText('Connected to ESP32_GONIOMETER')).toBeTruthy();
    expect(screen.getByText('Disconnect')).toBeTruthy();
  });

  it('shows a connection error inline', async () => {
    await setup();
    await press(screen.getByText('Bluetooth'));
    fakeBt.failNextConnect = new Error('read failed, socket might closed');
    await press(screen.getByText('ESP32_GONIOMETER'));

    expect(screen.getByText('read failed, socket might closed')).toBeTruthy();
    expect(screen.getByText('Disconnected')).toBeTruthy();
  });

  it('warns when the Bluetooth permission is denied', async () => {
    permissions.mockResolvedValue({ canConnect: false, canScan: false });
    await setup();
    await press(screen.getByText('Bluetooth'));

    expect(screen.getByText(/permission was denied/)).toBeTruthy();
    expect(screen.getByText('Open settings')).toBeTruthy();
    expect(bt.listBondedDevices).not.toHaveBeenCalled();
  });

  it('offers to turn Bluetooth on, then lists devices', async () => {
    bt.isBluetoothEnabled.mockResolvedValueOnce(false);
    await setup();
    await press(screen.getByText('Bluetooth'));
    expect(screen.getByText('Bluetooth is turned off.')).toBeTruthy();
    expect(screen.queryByText('ESP32_GONIOMETER')).toBeNull();

    await press(screen.getByText('Turn on'));
    expect(bt.requestBluetoothEnabled).toHaveBeenCalled();
    expect(screen.getByText('ESP32_GONIOMETER')).toBeTruthy();
  });

  it('scans for nearby devices and shows their signal strength', async () => {
    bt.discoverDevices.mockResolvedValue([{ ...GONIO, bonded: false, rssi: -58 }]);
    await setup();
    await press(screen.getByText('Bluetooth'));
    await press(screen.getByText('Scan'));

    expect(bt.discoverDevices).toHaveBeenCalled();
    expect(screen.getByText('-58 dBm')).toBeTruthy();
    expect(screen.queryByText('Headphones')).toBeNull();
  });

  it('disables Scan when only paired devices are allowed', async () => {
    permissions.mockResolvedValue({ canConnect: true, canScan: false });
    await setup();
    await press(screen.getByText('Bluetooth'));
    await press(screen.getByText('Scan'));
    expect(bt.discoverDevices).not.toHaveBeenCalled();
  });

  it('switching source disconnects and starts a new session', async () => {
    const { ctx } = await setup();
    await press(screen.getByText('Connect to the simulator'));
    await act(async () => {
      await ctx().sendCommand('S');
      await jest.advanceTimersByTimeAsync(2000);
    });
    expect(ctx().sessionElapsedMs).toBeGreaterThan(0);

    await press(screen.getByText('Bluetooth'));
    expect(ctx().connectionState).toBe('DISCONNECTED');
    expect(ctx().isStreaming).toBe(false);
    expect(ctx().sessionElapsedMs).toBe(0);
    expect(Number.isNaN(ctx().metrics.leftAngle)).toBe(true);
  });
});
