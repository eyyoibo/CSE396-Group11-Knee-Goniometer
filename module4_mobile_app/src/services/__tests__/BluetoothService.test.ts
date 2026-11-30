/**
 * @file BluetoothService.test.ts
 * @brief Tests for the Bluetooth SPP data source and device discovery.
 *
 * react-native-bluetooth-classic needs real hardware, so it is replaced by a
 * fake that records calls and lets the test push bytes or drop the link.
 */

import { NativeModules } from 'react-native';
import RNBluetoothClassic from 'react-native-bluetooth-classic';

import { TelemetryClient } from '../../data/TelemetryClient';
import { encodePacket, TelemetryData } from '../../protocol/packet';
import { bytesToBase64 } from '../../utils/base64';
import {
  BluetoothSppSource,
  discoverDevices,
  isBluetoothSupported,
  listBondedDevices,
} from '../BluetoothService';

jest.mock('react-native-bluetooth-classic', () => ({
  __esModule: true,
  default: {
    isBluetoothEnabled: jest.fn(),
    requestBluetoothEnabled: jest.fn(),
    getBondedDevices: jest.fn(),
    startDiscovery: jest.fn(),
    cancelDiscovery: jest.fn(),
    connectToDevice: jest.fn(),
    onDeviceDisconnected: jest.fn(),
  },
}));

const lib = RNBluetoothClassic as unknown as Record<string, jest.Mock>;
const ADDRESS = '24:6F:28:AA:BB:CC';

/** A fake connected device: records writes and lets the test push data. */
function fakeDevice(address = ADDRESS) {
  let listener: ((event: { data: string }) => void) | null = null;
  return {
    address,
    write: jest.fn().mockResolvedValue(true),
    disconnect: jest.fn().mockResolvedValue(true),
    onDataReceived: jest.fn((l: (event: { data: string }) => void) => {
      listener = l;
      return { remove: jest.fn(() => { listener = null; }) };
    }),
    /** Delivers bytes the way Android does: base64 with a line break every 76 chars. */
    receive(bytes: Uint8Array) {
      const encoded = bytesToBase64(bytes).replace(/(.{76})/g, '$1\n');
      listener?.({ data: encoded });
    },
    /** Delivers a raw event payload as-is (e.g. invalid base64). */
    receiveRaw(data: string) {
      listener?.({ data });
    },
    get hasListener() {
      return listener !== null;
    },
  };
}

let dropLink: (address: string) => void;

beforeEach(() => {
  jest.useFakeTimers();
  Object.values(lib).forEach((fn) => fn.mockReset());
  lib.onDeviceDisconnected.mockImplementation((l: (e: { device: { address: string } }) => void) => {
    dropLink = (address) => l({ device: { address } });
    return { remove: jest.fn(() => { dropLink = () => {}; }) };
  });
});

afterEach(() => {
  jest.useRealTimers();
});

function connectedSource(device = fakeDevice(), options = {}) {
  lib.connectToDevice.mockResolvedValue(device);
  const source = new BluetoothSppSource({ reconnectAttempts: 3, reconnectDelayMs: 1000, ...options });
  source.setTargetDevice(ADDRESS);
  const states: string[] = [];
  source.onStateChange((s) => states.push(s));
  return { source, device, states };
}

const packet = (seq: number): TelemetryData => ({
  sequenceNumber: seq,
  timestampMs: seq * 20,
  leftCount: seq,
  rightCount: -seq,
  leftAngle: seq * 0.018,
  rightAngle: -seq * 0.018,
});

describe('BluetoothSppSource', () => {
  it('refuses to connect before a device is selected', async () => {
    const source = new BluetoothSppSource();
    await expect(source.connect()).rejects.toThrow('No Bluetooth device selected');
    expect(source.getState()).toBe('DISCONNECTED');
  });

  it('opens an RFCOMM socket in binary mode', async () => {
    const { source, states } = connectedSource();
    await source.connect();
    expect(lib.connectToDevice).toHaveBeenCalledWith(
      ADDRESS,
      expect.objectContaining({ connectorType: 'rfcomm', connectionType: 'binary' }),
    );
    expect(states).toEqual(['CONNECTING', 'CONNECTED']);
  });

  it('returns to DISCONNECTED and rethrows when the connection fails', async () => {
    lib.connectToDevice.mockRejectedValue(new Error('read failed, socket might closed'));
    const source = new BluetoothSppSource();
    source.setTargetDevice(ADDRESS);
    await expect(source.connect()).rejects.toThrow('socket might closed');
    expect(source.getState()).toBe('DISCONNECTED');
  });

  it('delivers packets end to end through TelemetryClient', async () => {
    const { source, device } = connectedSource();
    const client = new TelemetryClient(source);
    const received: TelemetryData[] = [];
    client.onPacket((p) => received.push(p));
    await client.connect();

    const stream = new Uint8Array(28 * 3);
    [1, 2, 3].forEach((seq, i) => stream.set(encodePacket(packet(seq)), i * 28));
    // Arbitrary chunking, as over a real Bluetooth link.
    device.receive(stream.subarray(0, 40));
    device.receive(stream.subarray(40));

    expect(received.map((p) => p.sequenceNumber)).toEqual([1, 2, 3]);
    expect(received[1].leftAngle).toBeCloseTo(0.036, 5);
  });

  it('writes command bytes as base64', async () => {
    const { source, device } = connectedSource();
    const client = new TelemetryClient(source);
    await client.connect();
    await client.sendCommand('S');
    expect(device.write).toHaveBeenCalledWith('Uw==', 'base64');
  });

  it('refuses to write while disconnected', async () => {
    const source = new BluetoothSppSource();
    await expect(source.write(Uint8Array.of(0x53))).rejects.toThrow('not connected');
  });

  it('closes the socket on disconnect and does not reconnect', async () => {
    const { source, device, states } = connectedSource();
    await source.connect();
    await source.disconnect();
    expect(device.disconnect).toHaveBeenCalled();
    expect(device.hasListener).toBe(false);

    dropLink(ADDRESS);
    await jest.advanceTimersByTimeAsync(10_000);
    expect(lib.connectToDevice).toHaveBeenCalledTimes(1);
    expect(states).toEqual(['CONNECTING', 'CONNECTED', 'DISCONNECTED']);
  });

  it('reconnects automatically after an unexpected drop', async () => {
    const first = fakeDevice();
    const { source, states } = connectedSource(first);
    await source.connect();

    const second = fakeDevice();
    lib.connectToDevice.mockResolvedValue(second);
    dropLink(ADDRESS);
    expect(source.getState()).toBe('RECONNECTING');

    await jest.advanceTimersByTimeAsync(1000);
    expect(source.getState()).toBe('CONNECTED');
    expect(states).toEqual(['CONNECTING', 'CONNECTED', 'RECONNECTING', 'CONNECTED']);

    // Data now flows from the new socket.
    const chunks: Uint8Array[] = [];
    source.onData((c) => chunks.push(c));
    second.receive(Uint8Array.of(1, 2, 3));
    expect(Array.from(chunks[0])).toEqual([1, 2, 3]);
  });

  it('retries a limited number of times, then gives up', async () => {
    const { source, states } = connectedSource();
    await source.connect();
    lib.connectToDevice.mockRejectedValue(new Error('unreachable'));

    dropLink(ADDRESS);
    await jest.advanceTimersByTimeAsync(3 * 1000);
    expect(lib.connectToDevice).toHaveBeenCalledTimes(1 + 3);
    expect(source.getState()).toBe('DISCONNECTED');
    expect(states[states.length - 1]).toBe('DISCONNECTED');
  });

  it('stops reconnecting when the user disconnects', async () => {
    const { source } = connectedSource();
    await source.connect();
    dropLink(ADDRESS);
    await source.disconnect();
    await jest.advanceTimersByTimeAsync(10_000);
    expect(lib.connectToDevice).toHaveBeenCalledTimes(1);
    expect(source.getState()).toBe('DISCONNECTED');
  });

  it('ignores disconnect events from other devices', async () => {
    const { source } = connectedSource();
    await source.connect();
    dropLink('00:11:22:33:44:55');
    expect(source.getState()).toBe('CONNECTED');
  });

  it('still detects a link loss after the selected device is forgotten', async () => {
    const { source, states } = connectedSource();
    await source.connect();
    // Settings > Forget Device while connected clears the target.
    source.setTargetDevice(null);

    lib.connectToDevice.mockResolvedValue(fakeDevice());
    dropLink(ADDRESS);
    expect(source.getState()).toBe('RECONNECTING');

    await jest.advanceTimersByTimeAsync(1000);
    // The reconnect goes back to the device that dropped.
    expect(lib.connectToDevice).toHaveBeenLastCalledWith(ADDRESS, expect.anything());
    expect(states).toEqual(['CONNECTING', 'CONNECTED', 'RECONNECTING', 'CONNECTED']);
  });

  it('reconnects to the dropped device, not to a newly selected one', async () => {
    const { source } = connectedSource();
    await source.connect();
    source.setTargetDevice('00:11:22:33:44:55');

    dropLink('00:11:22:33:44:55');
    expect(source.getState()).toBe('CONNECTED');

    dropLink(ADDRESS);
    await jest.advanceTimersByTimeAsync(1000);
    expect(lib.connectToDevice).toHaveBeenLastCalledWith(ADDRESS, expect.anything());

    // The new choice applies to the next manual connect.
    await source.disconnect();
    await source.connect();
    expect(lib.connectToDevice).toHaveBeenLastCalledWith('00:11:22:33:44:55', expect.anything());
  });

  it('drops an invalid data chunk without throwing into the native callback', async () => {
    const { source, device } = connectedSource();
    await source.connect();
    const chunks: Uint8Array[] = [];
    source.onData((c) => chunks.push(c));

    expect(() => device.receiveRaw('@@ not base64 @@')).not.toThrow();
    expect(chunks).toHaveLength(0);

    device.receive(Uint8Array.of(7, 8, 9));
    expect(Array.from(chunks[0])).toEqual([7, 8, 9]);
  });

  it('does not let a failing data listener throw into the native callback', async () => {
    const { source, device } = connectedSource();
    await source.connect();
    source.onData(() => {
      throw new Error('listener bug');
    });
    expect(() => device.receive(Uint8Array.of(1))).not.toThrow();
    expect(source.getState()).toBe('CONNECTED');
  });
});

describe('device discovery', () => {
  const native = (name: string, address: string, extra: unknown = {}, bonded = false) => ({
    name, address, bonded, extra,
  });

  it('lists paired devices with the goniometer first', async () => {
    lib.getBondedDevices.mockResolvedValue([
      native('Headphones', '11:11:11:11:11:11'),
      native('ESP32_GONIOMETER', ADDRESS),
    ]);
    const devices = await listBondedDevices();
    expect(devices.map((d) => d.name)).toEqual(['ESP32_GONIOMETER', 'Headphones']);
    expect(devices.every((d) => d.bonded && d.rssi === null)).toBe(true);
  });

  it('merges scan results with paired devices and keeps the scan RSSI', async () => {
    lib.getBondedDevices.mockResolvedValue([native('ESP32_GONIOMETER', ADDRESS)]);
    lib.startDiscovery.mockResolvedValue([
      native('ESP32_GONIOMETER', ADDRESS, new Map([['rssi', -58]])),
      native('Speaker', '22:22:22:22:22:22', { rssi: -40 }),
      native('', '33:33:33:33:33:33', { rssi: -32768 }),
    ]);
    const devices = await discoverDevices();
    expect(devices).toEqual([
      { name: 'ESP32_GONIOMETER', address: ADDRESS, bonded: true, rssi: -58 },
      { name: 'Speaker', address: '22:22:22:22:22:22', bonded: false, rssi: -40 },
      // Unnamed device falls back to its address; unknown RSSI becomes null.
      { name: '33:33:33:33:33:33', address: '33:33:33:33:33:33', bonded: false, rssi: null },
    ]);
  });

  it('reports Bluetooth as unsupported without the native module (Expo Go)', () => {
    const modules = NativeModules as Record<string, unknown>;
    const saved = modules.RNBluetoothClassic;
    delete modules.RNBluetoothClassic;
    expect(isBluetoothSupported()).toBe(false);
    modules.RNBluetoothClassic = {};
    expect(isBluetoothSupported()).toBe(true);
    modules.RNBluetoothClassic = saved;
  });
});
