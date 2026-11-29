/**
 * @file packet.ts
 * @brief Decoding and encoding of the 28-byte telemetry packet.
 *
 * Field layout (little-endian, packed):
 *   [0-1]   header       0xAA 0x55
 *   [2-5]   seq          uint32
 *   [6-9]   timestampMs  uint32
 *   [10-13] leftCount    int32
 *   [14-17] rightCount   int32
 *   [18-21] leftAngle    float32 (degrees)
 *   [22-25] rightAngle   float32 (degrees)
 *   [26-27] crc16        uint16, over the first 26 bytes
 *
 * encodePacket is used by the mock data source and the tests.
 */

import {
  CRC_PAYLOAD_SIZE,
  PACKET_HEADER_0,
  PACKET_HEADER_1,
  PACKET_SIZE,
  PacketOffset,
} from '../config/protocol';
import { crc16Ccitt } from './crc16';

export interface TelemetryData {
  sequenceNumber: number;
  timestampMs: number;
  leftCount: number;
  rightCount: number;
  leftAngle: number;
  rightAngle: number;
}

export type ParseResult =
  | { ok: true; packet: TelemetryData }
  | { ok: false; error: 'length' | 'header' | 'crc' };

/** Validates and decodes a packet. On failure, returns the reason. */
export function parsePacket(bytes: Uint8Array): ParseResult {
  if (bytes.length !== PACKET_SIZE) {
    return { ok: false, error: 'length' };
  }
  if (bytes[0] !== PACKET_HEADER_0 || bytes[1] !== PACKET_HEADER_1) {
    return { ok: false, error: 'header' };
  }

  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const expectedCrc = view.getUint16(PacketOffset.crc16, true);
  if (crc16Ccitt(bytes, 0, CRC_PAYLOAD_SIZE) !== expectedCrc) {
    return { ok: false, error: 'crc' };
  }

  return {
    ok: true,
    packet: {
      sequenceNumber: view.getUint32(PacketOffset.seq, true),
      timestampMs: view.getUint32(PacketOffset.timestampMs, true),
      leftCount: view.getInt32(PacketOffset.leftCount, true),
      rightCount: view.getInt32(PacketOffset.rightCount, true),
      leftAngle: view.getFloat32(PacketOffset.leftAngle, true),
      rightAngle: view.getFloat32(PacketOffset.rightAngle, true),
    },
  };
}

/** Builds a 28-byte packet with a computed CRC from the given fields. */
export function encodePacket(data: TelemetryData): Uint8Array {
  const bytes = new Uint8Array(PACKET_SIZE);
  const view = new DataView(bytes.buffer);

  bytes[0] = PACKET_HEADER_0;
  bytes[1] = PACKET_HEADER_1;
  view.setUint32(PacketOffset.seq, data.sequenceNumber, true);
  view.setUint32(PacketOffset.timestampMs, data.timestampMs, true);
  view.setInt32(PacketOffset.leftCount, data.leftCount, true);
  view.setInt32(PacketOffset.rightCount, data.rightCount, true);
  view.setFloat32(PacketOffset.leftAngle, data.leftAngle, true);
  view.setFloat32(PacketOffset.rightAngle, data.rightAngle, true);
  view.setUint16(PacketOffset.crc16, crc16Ccitt(bytes, 0, CRC_PAYLOAD_SIZE), true);

  return bytes;
}
