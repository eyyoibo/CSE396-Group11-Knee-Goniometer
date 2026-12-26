/**
 * @file DataSource.ts
 * @brief Common interface the app uses to talk to the ESP32.
 *
 * A data source only carries raw bytes: it emits incoming bytes and writes
 * command bytes. Packet parsing happens in TelemetryClient, so the mock
 * source and the real Bluetooth source go through the same code path.
 */

import { Unsubscribe } from '../utils/Emitter';

/**
 * RECONNECTING: the link dropped unexpectedly and the source is retrying on
 * its own. Unlike CONNECTING, it continues the current session.
 */
export type ConnectionState =
  | 'DISCONNECTED'
  | 'SCANNING'
  | 'CONNECTING'
  | 'CONNECTED'
  | 'RECONNECTING';

export type DataSourceKind = 'mock' | 'bluetooth';

export interface DataSource {
  readonly kind: DataSourceKind;

  getState(): ConnectionState;

  connect(): Promise<void>;

  disconnect(): Promise<void>;

  /** Writes raw bytes to the device. Throws if not connected. */
  write(bytes: Uint8Array): Promise<void>;

  /** Listens for raw byte chunks coming from the device. */
  onData(listener: (chunk: Uint8Array) => void): Unsubscribe;

  onStateChange(listener: (state: ConnectionState) => void): Unsubscribe;

  /** Chooses which device connect() opens. Only sources with a device list implement it. */
  setTargetDevice?(address: string | null): void;

  /** Simulator only: hold both knees at an angle (dragging the figure), null = automatic motion. */
  setManualKnee?(angleDeg: number | null): void;

  /** Simulator only: the person finishes the squat and then stands still, until false. */
  setStanding?(standing: boolean): void;
}
