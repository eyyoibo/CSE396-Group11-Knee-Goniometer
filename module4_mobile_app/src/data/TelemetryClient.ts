/**
 * @file TelemetryClient.ts
 * @brief Veri kaynagi ile ekranlar arasindaki katman.
 *
 * Kaynaktan gelen ham baytlari PacketStreamParser'dan gecirir ve cozulmus
 * paketleri yayinlar. Z/S/P komutlarini baytlara cevirip kaynaga yazar.
 * Kaynak sahte de olsa gercek Bluetooth da olsa ayni sekilde calisir.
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

  /** Kaynak dinleyicisini birakir; istemci artik kullanilmayacaksa cagrilir. */
  dispose(): void {
    this.sourceSubscription();
    this.packetEmitter.clear();
  }
}
