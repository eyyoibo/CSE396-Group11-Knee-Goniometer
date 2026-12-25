/**
 * @file LibKg.ts
 * @brief The C functions of cpp/kg_mobile.h as TypeScript sees them.
 *
 * The names are those of the header without `kg_mobile_`, for example
 * `linkUpdate` for `kg_mobile_link_update`. Arrays are passed by reference:
 * the C code reads and changes them in place. The order of the values in an
 * array is that of the enums in the header, repeated here.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

/** State of a C object. It lives in JavaScript memory and is freed with the array. */
export type State = Float64Array;

export interface LibKg {
  stateSize(kind: number): number;

  streamInit(stream: State): void;
  streamResync(stream: State): void;
  feed(stream: State, link: State, history: State, data: Uint8Array, length: number, nowMs: number, out: Float64Array): number;
  streamCounters(stream: State, out: Float64Array): void;
  encodePacket(values: Float64Array, out: Uint8Array): void;

  linkInit(link: State, rateWindowMs: number, spacingWindow: number): void;
  linkUpdate(link: State, seq: number, deviceMs: number, hostMs: number): void;
  linkSnapshot(link: State, nowMs: number, out: Float64Array): void;

  historyInit(history: State, keepMs: number, offsetWindow: number, maxGapMs: number): void;
  historyAdd(history: State, hostMs: number, deviceMs: number, leftDeg: number, rightDeg: number): number;
  historyValueAt(history: State, tMs: number, side: number): number;
  historyLatest(history: State): number;

  pairerInit(pairer: State, maxWaitMs: number): void;
  pairerPush(pairer: State, tMs: number, side: number, cameraDeg: number): void;
  pair(pairer: State, history: State, window: State, nowMs: number, out: Float64Array): number;

  windowInit(window: State, windowMs: number): void;
  windowAdd(window: State, tMs: number, encoderDeg: number, cameraDeg: number): void;
  windowStats(window: State, out: Float64Array): number;
  agreement(encoder: Float64Array, camera: Float64Array, count: number, out: Float64Array): void;

  cameraInit(camera: State): void;
  cameraSmoothing(camera: State, kneeCutoffHz: number, ankleCutoffHz: number, sampleHz: number): void;
  cameraReset(camera: State): void;
  cameraFrame(camera: State, pairer: State, input: Float64Array, out: Float64Array): void;

  commandBuild(letter: number, a: number, b: number, out: Uint8Array, capacity: number): number;
  commandParse(text: Uint8Array, length: number, out: Float64Array): number;
  csvRows(rows: Float64Array, count: number, out: Uint8Array, capacity: number): number;

  logInit(log: State): void;
  logRequest(log: State, letter: number, a: number, b: number, first: number, total: number): number;
  logPoll(log: State, nowMs: number, line: Uint8Array, capacity: number, event: Float64Array): number;
  logFeed(log: State, data: Uint8Array, from: number, length: number, nowMs: number, event: Float64Array, image: Uint8Array): number;
  logCrc(data: Uint8Array, length: number): number;
  logChecksum(checksum: number, index: number, length: number, crc: number): number;
  logDecode(image: Uint8Array, length: number, out: Float64Array): number;
  boardInit(board: State, keep: number): void;
  boardSettings(board: State, leftOffset: number, rightOffset: number, leftDirection: number, rightDirection: number, ratio: number, clamp: number): void;
  boardCommand(board: State, line: Uint8Array, length: number, uptimeMs: number, random: number): number;
  boardSample(board: State, uptimeMs: number, leftCount: number, rightCount: number): number;
  boardPoll(board: State, uptimeMs: number, frame: Uint8Array): number;
  boardDisconnect(board: State): void;
}

/** kg_mobile_kind_t */
export const Kind = {
  stream: 0, link: 1, history: 2, pairer: 3, window: 4, camera: 5, log: 6, board: 7,
} as const;

/** kg_status_t values the app tells apart. */
export const Status = { ok: 0, format: -3, range: -5 } as const;

/** kg_side_t */
export const SideIndex = { none: -1, left: 0, right: 1 } as const;

export const sideName = (index: number): 'left' | 'right' => (index === SideIndex.right ? 'right' : 'left');

export const PACKET_VALUES = 6;
/** Packets one call of feed() returns at most. */
export const FEED_PACKETS = 64;
export const PAIR_VALUES = 4;
export const PAIRER_CAPACITY = 256;
export const FRAME_VALUES = 5 + 4 * 33;
export const ROW_VALUES = 11;
export const ROW_BYTES = 320;

/** kg_log_event_kind_t */
export const LogEventKind = {
  none: 0, status: 1, recording: 2, listEnd: 3, sector: 4, fetchEnd: 5, answer: 6, failed: 7,
} as const;

/** kg_log_result_t */
export const LogResult = {
  ok: 0, argument: 1, busy: 2, full: 3, notFound: 4, checksum: 5, flash: 6, timeout: 7,
} as const;

/** kg_log_end_t */
export const LogEnd = { none: 0, user: 1, full: 2, error: 3 } as const;

/** Values of an event: kind, letter, result, silent, id, then those of the kind from LOG_EVENT_DATA on. */
export const LOG_EVENT_VALUES = 15;
export const LOG_EVENT_DATA = 5;
/** KG_LOG_IMAGE_MAX, KG_LOG_SECTOR_SAMPLES, KG_LOG_COMMAND_MAX + 1, KG_LOG_FRAME_MAX */
export const LOG_IMAGE_BYTES = 4092;
export const LOG_SECTOR_SAMPLES = 1360;
export const LOG_LINE_BYTES = 33;
export const LOG_FRAME_BYTES = 559;
