/**
 * @file PacketStreamParser.ts
 * @brief Extracts telemetry packets from a raw byte stream.
 *
 * Bluetooth data does not arrive on packet boundaries but in arbitrary
 * chunks. This class buffers incoming chunks, searches for the 0xAA 0x55
 * header and validates each 28-byte packet with its CRC. On a corrupt
 * packet it skips one byte and searches again (resynchronization). Gaps
 * in the sequence number are counted as lost packets.
 */

import { PACKET_HEADER_0, PACKET_HEADER_1, PACKET_SIZE } from '../config/protocol';
import { parsePacket, TelemetryData } from './packet';

export interface StreamStats {
  /** Packets that passed validation and were delivered. */
  validPackets: number;
  /** Packets dropped because of a CRC error. */
  crcErrors: number;
  /** Bytes skipped while searching for a header. */
  discardedBytes: number;
  /** Packets estimated as lost from sequence-number gaps. */
  lostPackets: number;
}

/** Upper bound of the buffer; older data is dropped when exceeded. */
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

  /** Appends incoming bytes and returns every complete, valid packet. */
  push(chunk: Uint8Array): TelemetryData[] {
    this.append(chunk);
    const packets: TelemetryData[] = [];

    let offset = 0;
    while (this.buffer.length - offset >= PACKET_SIZE) {
      const headerIndex = this.findHeader(offset);
      if (headerIndex === -1) {
        // The last byte may be the first half of the next header; keep it.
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
        // False header or corrupt packet: advance one byte and search again.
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

  /**
   * Drops buffered bytes and the sequence reference but keeps the statistics.
   * Used after a connection drop: the next packet starts a fresh sequence,
   * so packets missed while offline are not counted as lost.
   */
  resync(): void {
    this.buffer = new Uint8Array(0);
    this.lastSequence = null;
  }

  /** Clears the buffer and statistics (e.g. on a new connection). */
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
    // A smaller sequence number means the device restarted.
    this.lastSequence = sequence;
  }
}
