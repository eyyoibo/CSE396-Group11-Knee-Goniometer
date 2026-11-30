/**
 * @file BluetoothService.ts
 * @brief Bluetooth Classic SPP data source and device discovery for the ESP32.
 *
 * BluetoothSppSource implements the same DataSource interface as the mock
 * ESP32, so the parser, the screens and the tests run unchanged on top of
 * real hardware. It opens an RFCOMM socket in "binary" mode, forwards the
 * raw bytes, writes the Z/S/P command bytes and reconnects automatically if
 * the link drops unexpectedly.
 *
 * Requires the native module, i.e. a development build (npx expo run:android).
 * In Expo Go the library loads but isBluetoothSupported() returns false.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { NativeModules } from 'react-native';
import RNBluetoothClassic, {
  BluetoothDevice,
  BluetoothEventSubscription,
  BluetoothNativeDevice,
} from 'react-native-bluetooth-classic';

import {
  RECONNECT_DELAY_MS,
  RECONNECT_MAX_ATTEMPTS,
  SPP_CONNECTION_OPTIONS,
} from '../config/bluetooth';
import { DEVICE_NAME } from '../config/protocol';
import { ConnectionState, DataSource } from '../data/DataSource';
import { base64ToBytes, bytesToBase64 } from '../utils/base64';
import { Emitter } from '../utils/Emitter';

/* ============================ Device discovery ============================ */

export interface BluetoothDeviceInfo {
  name: string;
  address: string;
  /** Already paired in the phone's Bluetooth settings. */
  bonded: boolean;
  /** Signal strength in dBm; only known for devices found by discovery. */
  rssi: number | null;
}

/** True when the native Bluetooth module is present (development build). */
export function isBluetoothSupported(): boolean {
  return Boolean(NativeModules.RNBluetoothClassic);
}

export async function isBluetoothEnabled(): Promise<boolean> {
  return RNBluetoothClassic.isBluetoothEnabled();
}

/** Asks the user to turn Bluetooth on (Android system dialog). */
export async function requestBluetoothEnabled(): Promise<boolean> {
  return RNBluetoothClassic.requestBluetoothEnabled();
}

function readRssi(device: BluetoothNativeDevice): number | null {
  const extra = device.extra as unknown;
  const raw = extra instanceof Map
    ? extra.get('rssi')
    : (extra as Record<string, unknown> | undefined)?.rssi;
  // Android reports Short.MIN_VALUE when the RSSI is unknown.
  return typeof raw === 'number' && raw > -32768 ? raw : null;
}

function toInfo(device: BluetoothNativeDevice, bonded: boolean): BluetoothDeviceInfo {
  return {
    name: device.name || device.address,
    address: device.address,
    bonded,
    rssi: readRssi(device),
  };
}

/** Sorts the goniometer first, then by signal strength, then by name. */
export function sortDevices(devices: BluetoothDeviceInfo[]): BluetoothDeviceInfo[] {
  const isTarget = (d: BluetoothDeviceInfo) => (d.name === DEVICE_NAME ? 0 : 1);
  return [...devices].sort((a, b) => isTarget(a) - isTarget(b)
    || (b.rssi ?? -999) - (a.rssi ?? -999)
    || a.name.localeCompare(b.name));
}

/** Devices already paired with the phone. */
export async function listBondedDevices(): Promise<BluetoothDeviceInfo[]> {
  const devices = await RNBluetoothClassic.getBondedDevices();
  return sortDevices(devices.map((d) => toInfo(d, true)));
}

/**
 * Runs a discovery scan (about 12 s on Android) and returns the devices found,
 * merged with the paired ones. Paired entries take the scan's RSSI if seen.
 */
export async function discoverDevices(): Promise<BluetoothDeviceInfo[]> {
  const [bonded, found] = await Promise.all([
    RNBluetoothClassic.getBondedDevices(),
    RNBluetoothClassic.startDiscovery(),
  ]);
  const byAddress = new Map<string, BluetoothDeviceInfo>();
  bonded.forEach((d) => byAddress.set(d.address, toInfo(d, true)));
  found.forEach((d) => {
    const scanned = toInfo(d, Boolean(d.bonded));
    const known = byAddress.get(d.address);
    byAddress.set(d.address, known ? { ...known, rssi: scanned.rssi } : scanned);
  });
  return sortDevices([...byAddress.values()]);
}

export async function cancelDiscovery(): Promise<void> {
  await RNBluetoothClassic.cancelDiscovery();
}

/* ============================== Data source =============================== */

export interface BluetoothSppOptions {
  reconnectAttempts?: number;
  reconnectDelayMs?: number;
}

export class BluetoothSppSource implements DataSource {
  readonly kind = 'bluetooth' as const;

  private state: ConnectionState = 'DISCONNECTED';

  private targetAddress: string | null = null;

  /**
   * Address of the open (or reconnecting) socket. Kept apart from
   * targetAddress so that choosing or forgetting a device while connected
   * does not hide a link loss or redirect the automatic reconnect.
   */
  private connectedAddress: string | null = null;

  private device: BluetoothDevice | null = null;

  private readSubscription: BluetoothEventSubscription | null = null;

  private disconnectSubscription: BluetoothEventSubscription | null = null;

  private reconnectTimer: ReturnType<typeof setTimeout> | null = null;

  /** Set by disconnect(); stops automatic reconnects. */
  private closedByUser = false;

  private readonly reconnectAttempts: number;

  private readonly reconnectDelayMs: number;

  private readonly dataEmitter = new Emitter<Uint8Array>();

  private readonly stateEmitter = new Emitter<ConnectionState>();

  constructor(options: BluetoothSppOptions = {}) {
    this.reconnectAttempts = options.reconnectAttempts ?? RECONNECT_MAX_ATTEMPTS;
    this.reconnectDelayMs = options.reconnectDelayMs ?? RECONNECT_DELAY_MS;
  }

  /** Chooses the device that the next connect() opens; an open connection is not affected. */
  setTargetDevice(address: string | null): void {
    this.targetAddress = address;
  }

  getTargetDevice(): string | null {
    return this.targetAddress;
  }

  getState(): ConnectionState {
    return this.state;
  }

  async connect(): Promise<void> {
    if (this.state === 'CONNECTED' || this.state === 'CONNECTING') {
      return;
    }
    if (this.targetAddress === null) {
      throw new Error('No Bluetooth device selected.');
    }
    this.cancelReconnect();
    this.closedByUser = false;
    this.setState('CONNECTING');
    try {
      await this.openSocket(this.targetAddress);
      this.setState('CONNECTED');
    } catch (error) {
      this.setState('DISCONNECTED');
      throw error;
    }
  }

  async disconnect(): Promise<void> {
    this.closedByUser = true;
    this.cancelReconnect();
    const { device } = this;
    this.releaseSocket();
    if (device !== null) {
      await device.disconnect().catch(() => false);
    }
    this.setState('DISCONNECTED');
  }

  async write(bytes: Uint8Array): Promise<void> {
    if (this.state !== 'CONNECTED' || this.device === null) {
      throw new Error('Device is not connected.');
    }
    await this.device.write(bytesToBase64(bytes), 'base64');
  }

  onData(listener: (chunk: Uint8Array) => void) {
    return this.dataEmitter.subscribe(listener);
  }

  onStateChange(listener: (state: ConnectionState) => void) {
    return this.stateEmitter.subscribe(listener);
  }

  private async openSocket(address: string): Promise<void> {
    const device = await RNBluetoothClassic.connectToDevice(address, SPP_CONNECTION_OPTIONS);
    if (this.closedByUser) {
      // disconnect() was called while the socket was opening.
      await device.disconnect().catch(() => false);
      throw new Error('Connection cancelled.');
    }
    this.device = device;
    this.connectedAddress = address;
    this.readSubscription = device.onDataReceived((event) => {
      // Nothing may escape into the native event callback: in a release build
      // an uncaught error there closes the app.
      try {
        this.dataEmitter.emit(base64ToBytes(event.data));
      } catch {
        // Drop the chunk; the packet parser resynchronizes on the next header.
      }
    });
    if (this.disconnectSubscription === null) {
      this.disconnectSubscription = RNBluetoothClassic.onDeviceDisconnected((event) => {
        if (event.device?.address === this.connectedAddress) {
          this.handleConnectionLost();
        }
      });
    }
  }

  private releaseSocket(): void {
    this.readSubscription?.remove();
    this.readSubscription = null;
    this.disconnectSubscription?.remove();
    this.disconnectSubscription = null;
    this.device = null;
    this.connectedAddress = null;
  }

  private handleConnectionLost(): void {
    if (this.closedByUser || this.state !== 'CONNECTED') {
      return;
    }
    this.readSubscription?.remove();
    this.readSubscription = null;
    this.device = null;
    this.scheduleReconnect(1);
  }

  private scheduleReconnect(attempt: number): void {
    // Reconnect to the device that dropped, not to whatever is selected now.
    const address = this.connectedAddress;
    if (attempt > this.reconnectAttempts || address === null) {
      this.releaseSocket();
      this.setState('DISCONNECTED');
      return;
    }
    this.setState('RECONNECTING');
    this.reconnectTimer = setTimeout(async () => {
      this.reconnectTimer = null;
      try {
        await this.openSocket(address);
        if (!this.closedByUser) {
          this.setState('CONNECTED');
        }
      } catch {
        if (!this.closedByUser) {
          this.scheduleReconnect(attempt + 1);
        }
      }
    }, this.reconnectDelayMs);
  }

  private cancelReconnect(): void {
    if (this.reconnectTimer !== null) {
      clearTimeout(this.reconnectTimer);
      this.reconnectTimer = null;
    }
  }

  private setState(state: ConnectionState): void {
    if (this.state === state) {
      return;
    }
    this.state = state;
    this.stateEmitter.emit(state);
  }
}
