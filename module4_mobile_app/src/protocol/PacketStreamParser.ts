/**
 * @file PacketStreamParser.ts
 * @brief Turns the received byte stream into packets (libkg).
 *
 * Bluetooth delivers the bytes in chunks that ignore packet boundaries. The C
 * code searches the header, checks the CRC and, in the same call, enters each
 * packet into the link statistics and the encoder history: one call per chunk
 * is all a packet costs.
 */

import {
  FEED_PACKETS, Kind, libkg, newState, PACKET_VALUES,
} from '../../modules/knee-goniometer';
import { EncoderHistory } from '../comparison/LiveComparison';
import { LinkStats } from '../telemetry/LinkStats';
import { TelemetryData } from './packet';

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

export class PacketStreamParser {
  /** Rate, losses and timing of the received packets. */
  readonly link = new LinkStats();

  /** The received angles on the phone clock, for the comparison with the camera. */
  readonly history = new EncoderHistory();

  private readonly state = newState(Kind.stream);

  private readonly out = new Float64Array(1 + FEED_PACKETS * PACKET_VALUES);

  constructor() {
    this.reset();
  }

  /** Appends bytes that arrived at `nowMs` and returns every complete, valid packet. */
  push(chunk: Uint8Array, nowMs = Date.now()): TelemetryData[] {
    const { out } = this;
    const packets: TelemetryData[] = [];
    let rest = chunk;
    while (rest.length > 0) {
      const count = libkg.feed(this.state, this.link.state, this.history.state, rest, rest.length, nowMs, out);
      for (let i = 1; i <= count * PACKET_VALUES; i += PACKET_VALUES) {
        packets.push({
          sequenceNumber: out[i],
          timestampMs: out[i + 1],
          leftCount: out[i + 2],
          rightCount: out[i + 3],
          leftAngle: out[i + 4],
          rightAngle: out[i + 5],
        });
      }
      rest = rest.subarray(out[0]);
    }
    return packets;
  }

  getStats(): StreamStats {
    const values = new Float64Array(4);
    libkg.streamCounters(this.state, values);
    const [validPackets, crcErrors, discardedBytes, lostPackets] = values;
    return { validPackets, crcErrors, discardedBytes, lostPackets };
  }

  /**
   * Drops buffered bytes and the sequence reference but keeps the statistics.
   * Used after a connection drop: the next packet starts a fresh sequence,
   * so packets missed while offline are not counted as lost.
   */
  resync(): void {
    libkg.streamResync(this.state);
  }

  /** Clears the buffer and statistics (e.g. on a new connection). */
  reset(): void {
    libkg.streamInit(this.state);
  }
}
