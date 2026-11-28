/**
 * @file TelemetryClient.ts
 * @brief Layer between the data source and the screens.
 *
 * Runs the raw bytes from the source through PacketStreamParser and emits
 * decoded packets. Encodes Z/S/P commands into bytes and writes them to
 * the source. Works the same whether the source is the mock or real Bluetooth.
 */

import { Command } from '../config/protocol';
import { encodeCommand } from '../protocol/command';
import { TelemetryData } from '../protocol/packet';
import { PacketStreamParser, StreamStats } from '../protocol/PacketStreamParser';
import { Emitter, Unsubscribe } from '../utils/Emitter';
import { ConnectionState, DataSource } from './DataSource';

export class TelemetryClient {
  private readonly parser = new PacketStreamParser();

  private readonly packetEmitter = new Emitter<TelemetryData>();

  private readonly sourceSubscription: Unsubscribe;

  constructor(private readonly source: DataSource) {
    this.sourceSubscription = source.onData((chunk) => {
      this.parser.push(chunk).forEach((packet) => this.packetEmitter.emit(packet));
    });
  }

  get sourceKind() {
    return this.source.kind;
  }

  getState(): ConnectionState {
    return this.source.getState();
  }

  getStats(): StreamStats {
    return this.parser.getStats();
  }

  async connect(): Promise<void> {
    this.parser.reset();
    await this.source.connect();
  }

  async disconnect(): Promise<void> {
    await this.source.disconnect();
  }

  async sendCommand(command: Command): Promise<void> {
    await this.source.write(encodeCommand(command));
  }

  onPacket(listener: (packet: TelemetryData) => void): Unsubscribe {
    return this.packetEmitter.subscribe(listener);
  }

  onStateChange(listener: (state: ConnectionState) => void): Unsubscribe {
    return this.source.onStateChange(listener);
  }

  /** Releases the source listener; call when the client is no longer used. */
  dispose(): void {
    this.sourceSubscription();
    this.packetEmitter.clear();
  }
}
