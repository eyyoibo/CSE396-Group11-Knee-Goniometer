/**
 * @file PacketStreamParser.ts
 * @brief Bayt akisindan telemetri paketlerini cikaran ayristirici.
 *
 * Bluetooth verisi paket sinirlarina gore degil, rastgele parcalar halinde
 * gelir. Bu sinif gelen parcalari biriktirir, 0xAA 0x55 basligini arar,
 * 28 baytlik paketleri CRC ile dogrular. Bozuk bir pakette bir bayt
 * kaydirip basligi yeniden arar (senkron kurtarma). Sira numarasindaki
 * bosluklardan kayip paket sayisini hesaplar.
 */

import { PACKET_HEADER_0, PACKET_HEADER_1, PACKET_SIZE } from '../config/protocol';
import { parsePacket, TelemetryData } from './packet';

export interface StreamStats {
  /** Dogrulanip teslim edilen paket sayisi. */
  validPackets: number;
  /** CRC hatasi nedeniyle atilan paket sayisi. */
  crcErrors: number;
  /** Baslik aranirken atlanan bayt sayisi. */
  discardedBytes: number;
  /** Sira numarasi boslugundan tahmin edilen kayip paket sayisi. */
  lostPackets: number;
}

/** Biriktirme tamponunun ust siniri; asilirsa eski veri atilir. */
const MAX_BUFFER_SIZE = PACKET_SIZE * 64;

export class PacketStreamParser {
  private buffer = new Uint8Array(0);

  private lastSequence: number | null = null;

  private stats: StreamStats = {
    validPackets: 0,
    crcErrors: 0,
    discardedBytes: 0,
    lostPackets: 0,
  };

  /** Yeni gelen baytlari ekler ve tamamlanan gecerli paketleri dondurur. */
  push(chunk: Uint8Array): TelemetryData[] {
    this.append(chunk);
    const packets: TelemetryData[] = [];

    let offset = 0;
    while (this.buffer.length - offset >= PACKET_SIZE) {
      const headerIndex = this.findHeader(offset);
      if (headerIndex === -1) {
        // Son bayt bir sonraki basligin ilk yarisi olabilir; onu tut.
        const keepFrom = this.buffer[this.buffer.length - 1] === PACKET_HEADER_0
          ? this.buffer.length - 1
          : this.buffer.length;
        this.stats.discardedBytes += keepFrom - offset;
        offset = keepFrom;
        break;
      }

      this.stats.discardedBytes += headerIndex - offset;
      offset = headerIndex;
      if (this.buffer.length - offset < PACKET_SIZE) {
        break;
      }

      const result = parsePacket(this.buffer.subarray(offset, offset + PACKET_SIZE));
      if (result.ok) {
        this.trackSequence(result.packet.sequenceNumber);
        this.stats.validPackets += 1;
        packets.push(result.packet);
        offset += PACKET_SIZE;
      } else {
        // Sahte baslik veya bozuk paket: bir bayt ilerleyip yeniden ara.
        this.stats.crcErrors += 1;
        this.stats.discardedBytes += 1;
        offset += 1;
      }
    }

    this.buffer = this.buffer.slice(offset);
    return packets;
  }

  getStats(): StreamStats {
    return { ...this.stats };
  }

  /** Tamponu ve istatistikleri sifirlar (ornegin yeniden baglanmada). */
  reset(): void {
    this.buffer = new Uint8Array(0);
    this.lastSequence = null;
    this.stats = { validPackets: 0, crcErrors: 0, discardedBytes: 0, lostPackets: 0 };
  }

  private append(chunk: Uint8Array): void {
    const merged = new Uint8Array(this.buffer.length + chunk.length);
    merged.set(this.buffer, 0);
    merged.set(chunk, this.buffer.length);
    if (merged.length > MAX_BUFFER_SIZE) {
      const overflow = merged.length - MAX_BUFFER_SIZE;
      this.stats.discardedBytes += overflow;
      this.buffer = merged.slice(overflow);
    } else {
      this.buffer = merged;
    }
  }

  private findHeader(from: number): number {
    for (let i = from; i < this.buffer.length - 1; i += 1) {
      if (this.buffer[i] === PACKET_HEADER_0 && this.buffer[i + 1] === PACKET_HEADER_1) {
        return i;
      }
    }
    return -1;
  }

  private trackSequence(sequence: number): void {
    if (this.lastSequence !== null && sequence > this.lastSequence + 1) {
      this.stats.lostPackets += sequence - this.lastSequence - 1;
    }
    // Daha kucuk bir sira numarasi cihazin yeniden basladigini gosterir.
    this.lastSequence = sequence;
  }
}
