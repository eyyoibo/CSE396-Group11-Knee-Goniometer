/**
 * @file FakeBluetoothSource.ts
 * @brief Controllable stand-in for BluetoothSppSource in screen tests
 *        (not part of the app code).
 */

import { ConnectionState, DataSource } from '../data/DataSource';
import { Emitter } from '../utils/Emitter';

export class FakeBluetoothSource implements DataSource {
  readonly kind = 'bluetooth' as const;

  state: ConnectionState = 'DISCONNECTED';

  target: string | null = null;

  /** When set, the next connect() fails with this error. */
  failNextConnect: Error | null = null;

  readonly write = jest.fn(async (bytes: Uint8Array) => {
    void bytes;
  });

  private readonly data = new Emitter<Uint8Array>();

  private readonly states = new Emitter<ConnectionState>();

  getState() {
    return this.state;
  }

  setTargetDevice(address: string | null) {
    this.target = address;
  }

  async connect() {
    if (this.target === null) {
      throw new Error('No Bluetooth device selected.');
    }
    this.setState('CONNECTING');
    if (this.failNextConnect !== null) {
      const error = this.failNextConnect;
      this.failNextConnect = null;
      this.setState('DISCONNECTED');
      throw error;
    }
    this.setState('CONNECTED');
  }

  async disconnect() {
    this.setState('DISCONNECTED');
  }

  onData(listener: (chunk: Uint8Array) => void) {
    return this.data.subscribe(listener);
  }

  onStateChange(listener: (state: ConnectionState) => void) {
    return this.states.subscribe(listener);
  }

  setState(state: ConnectionState) {
    this.state = state;
    this.states.emit(state);
  }
}
