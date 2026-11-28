/**
 * @file BluetoothService.ts
 * @brief Bluetooth Classic SPP & BLE Service Management
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut
 */

import { ConnectionState } from '../data/DataSource';
import { parsePacket as decodePacket, TelemetryData } from '../protocol/packet';

export type { ConnectionState, TelemetryData };

export class BluetoothService {
  private static instance: BluetoothService;
  private state: ConnectionState = 'DISCONNECTED';
  private targetDeviceAddress: string | null = null;

  private constructor() {}

  public static getInstance(): BluetoothService {
    if (!BluetoothService.instance) {
      BluetoothService.instance = new BluetoothService();
    }
    return BluetoothService.instance;
  }

  /**
   * Scans for nearby Bluetooth devices advertising SPP services.
   * TODO: Call react-native-bluetooth-classic discovery
   */
  public async scanDevices(): Promise<any[]> {
    // TODO: Request runtime permissions (BLUETOOTH_SCAN, ACCESS_FINE_LOCATION)
    // TODO: Filter the device list (ESP32 devices first)
    throw new Error('scanDevices() not yet implemented.');
  }

  /**
   * Establishes an RFCOMM socket connection with the selected ESP32.
   * TODO: Open the SPP / RFCOMM socket
   */
  public async connect(deviceAddress: string): Promise<boolean> {
    // TODO: Set the connection state to 'CONNECTING'
    // TODO: Open the socket connection
    // TODO: On success, start the data listener
    throw new Error('connect() not yet implemented.');
  }

  /**
   * Terminates the active Bluetooth session.
   */
  public async disconnect(): Promise<void> {
    // TODO: Close the socket and stop the listener
    throw new Error('disconnect() not yet implemented.');
  }

  /**
   * Transmits a single-byte ASCII command to the hardware ('Z', 'S', 'P').
   */
  public async sendCommand(command: 'Z' | 'S' | 'P'): Promise<void> {
    // TODO: Write the command bytes to the open socket
    // TODO: Report transmission errors to the user
    throw new Error('sendCommand() not yet implemented.');
  }

  /**
   * Unpacks a 28-byte binary frame into a TelemetryData object.
   */
  public parsePacket(buffer: Uint8Array): TelemetryData | null {
    const result = decodePacket(buffer);
    return result.ok ? result.packet : null;
  }

  /**
   * Subscribes a listener callback to validated telemetry frames.
   */
  public onDataReceived(callback: (data: TelemetryData) => void): () => void {
    // TODO: Register the callback on an event emitter
    // TODO: Return an unsubscribe function
    return () => {};
  }
}
