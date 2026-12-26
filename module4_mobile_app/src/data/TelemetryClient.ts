/**
 * @file TelemetryClient.ts
 * @brief Layer between the data source and the screens.
 *
 * Runs the raw bytes from the source through PacketStreamParser and emits
 * decoded packets. Encodes Z/S/P commands and the R/F/G/D/C settings lines
 * into bytes and writes them to the source. Works the same whether the source is the mock or real Bluetooth.
 */

import { Command } from '../config/protocol';
import { encodeCommand } from '../protocol/command';
import { buildAll, DeviceSettings } from '../protocol/deviceCommands';
import { TelemetryData } from '../protocol/packet';
import { PacketStreamParser, StreamStats } from '../protocol/PacketStreamParser';
import { LinkSnapshot } from '../telemetry/LinkStats';
import { Emitter, Unsubscribe } from '../utils/Emitter';
import { ConnectionState, DataSource } from './DataSource';

export class TelemetryClient {
  private readonly parser = new PacketStreamParser();

  /** Received angles on the phone clock, for the comparison with the camera. */
  readonly history = this.parser.history;

  private readonly packetEmitter = new Emitter<TelemetryData>();

  private readonly sourceSubscriptions: Unsubscribe[];

  constructor(private readonly source: DataSource) {
    this.sourceSubscriptions = [
      source.onData((chunk) => {
        this.parser.push(chunk).forEach((packet) => this.packetEmitter.emit(packet));
      }),
      source.onStateChange((state) => {
        // Bytes from before the drop are stale and the sequence restarts.
        if (state === 'RECONNECTING') {
          this.parser.resync();
        }
        if (state === 'CONNECTING') {
          this.parser.link.reset();
        }
      }),
    ];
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

  /** Rate, losses, restarts and timing of the stream. */
  getLink(nowMs: number): LinkSnapshot {
    return this.parser.link.snapshot(nowMs);
  }

  /** Selects the device to open on connect() (no-op for the mock source). */
  setTargetDevice(address: string | null): void {
    this.source.setTargetDevice?.(address);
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

  /** Writes ASCII text (a settings line command with its terminator). */
  async sendText(text: string): Promise<void> {
    await this.source.write(Uint8Array.from(text, (ch) => ch.charCodeAt(0) & 0x7f));
  }

  /**
   * Sends all five settings commands, the rate last. Values are validated
   * first (DeviceCommandError), so nothing is written for an invalid set.
   */
  async applyDeviceSettings(settings: DeviceSettings): Promise<void> {
    const lines = buildAll(settings);
    for (const line of lines) {
      await this.sendText(line); // one line at a time, in order
    }
  }

  /** Simulator only: hold the knees at an angle, or null for the automatic motion. */
  setManualKnee(angleDeg: number | null): void {
    this.source.setManualKnee?.(angleDeg);
  }

  /** Asks the simulated person to stand still; a real one is asked on the screen. */
  setStanding(standing: boolean): void {
    this.source.setStanding?.(standing);
  }

  get supportsManualKnee(): boolean {
    return typeof this.source.setManualKnee === 'function';
  }

  onPacket(listener: (packet: TelemetryData) => void): Unsubscribe {
    return this.packetEmitter.subscribe(listener);
  }

  /** Received bytes as they are, for the answers about recordings on the device (BoardLog). */
  onBytes(listener: (chunk: Uint8Array) => void): Unsubscribe {
    return this.source.onData(listener);
  }

  onStateChange(listener: (state: ConnectionState) => void): Unsubscribe {
    return this.source.onStateChange(listener);
  }

  /** Releases the source listeners; call when the client is no longer used. */
  dispose(): void {
    this.sourceSubscriptions.forEach((unsubscribe) => unsubscribe());
    this.packetEmitter.clear();
  }
}
