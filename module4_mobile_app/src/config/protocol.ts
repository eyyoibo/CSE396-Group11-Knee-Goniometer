/**
 * @file protocol.ts
 * @brief ESP32 telemetry protocol constants.
 *
 * Source of truth: module1_hardware_encoder/include/telemetry_packet.h
 * Every value that must stay in sync with the firmware lives in this file.
 * Values marked "OPEN DECISION" are awaiting a team decision; if the
 * decision changes, only this file needs to be updated.
 */

/** Packet header bytes (0xAA 0x55). */
export const PACKET_HEADER_0 = 0xaa;
export const PACKET_HEADER_1 = 0x55;

/** Packet size in bytes. */
export const PACKET_SIZE = 28;

/** Number of bytes covered by the CRC (everything except the CRC field). */
export const CRC_PAYLOAD_SIZE = PACKET_SIZE - 2;

/** CRC-16/CCITT parameters (init 0xFFFF, polynomial 0x1021). */
export const CRC16_INIT = 0xffff;
export const CRC16_POLY = 0x1021;

/** Byte offsets of the packet fields (little-endian, packed struct). */
export const PacketOffset = {
  header: 0,
  seq: 2,
  timestampMs: 6,
  leftCount: 10,
  rightCount: 14,
  leftAngle: 18,
  rightAngle: 22,
  crc16: 26,
} as const;

/**
 * Encoder parameters: 5000 PPR with 4x quadrature -> 20000 counts per revolution.
 */
export const ENCODER_PPR = 5000;
export const QUADRATURE_MULTIPLIER = 4;
export const COUNTS_PER_REV = ENCODER_PPR * QUADRATURE_MULTIPLIER;
export const DEG_PER_COUNT = 360 / COUNTS_PER_REV;

/** Telemetry transmission rate. */
export const TX_FREQ_HZ = 50;
export const TX_PERIOD_MS = 1000 / TX_FREQ_HZ;

/** Control commands: Z = zero, S = start streaming, P = pause streaming. */
export type Command = 'Z' | 'S' | 'P';

/**
 * OPEN DECISION: whether a line terminator is appended to commands.
 * The firmware reads single bytes; a trailing '\n' would arrive as an extra byte.
 */
export const COMMAND_TERMINATOR = '';

/**
 * Bluetooth name advertised by the ESP32 SPP server
 * (docs/SCREENS.md and module1_hardware_encoder/README.md).
 */
export const DEVICE_NAME = 'ESP32_GONIOMETER';
