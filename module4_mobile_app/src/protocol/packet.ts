/**
 * @file packet.ts
 * @brief The 28-byte telemetry packet.
 *
 * The layout, the CRC and the decoding are in libkg (core/src/protocol.c);
 * received bytes go through PacketStreamParser. encodePacket is used by the
 * mock data source and the tests.
 */

import { libkg } from '../../modules/knee-goniometer';
import { PACKET_SIZE } from '../config/protocol';

export interface TelemetryData {
  sequenceNumber: number;
  timestampMs: number;
  leftCount: number;
  rightCount: number;
  leftAngle: number;
  rightAngle: number;
}

/** Builds a 28-byte packet with a computed CRC from the given fields. */
export function encodePacket(data: TelemetryData): Uint8Array {
  const bytes = new Uint8Array(PACKET_SIZE);
  // >>> 0 and | 0 bring the integers into the range of their 32-bit fields.
  libkg.encodePacket(Float64Array.of(
    data.sequenceNumber >>> 0,
    data.timestampMs >>> 0,
    data.leftCount | 0,
    data.rightCount | 0,
    data.leftAngle,
    data.rightAngle,
  ), bytes);
  return bytes;
}
