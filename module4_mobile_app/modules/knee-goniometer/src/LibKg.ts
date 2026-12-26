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

  zeroingStart(zeroing: State, nowMs: number): void;
  zeroingPacket(zeroing: State, nowMs: number, leftCount: number, rightCount: number, leftDeg: number, rightDeg: number): number;
  zeroingTick(zeroing: State, nowMs: number): number;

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

  bodyInit(body: State): void;
  bodyReset(body: State): void;
  bodySitting(body: State, sitting: number): void;
  bodyUpdate(body: State, nowMs: number, input: Float64Array, out: Float64Array): void;
  figureUpdate(body: State, nowMs: number, input: Float64Array): void;
  figureLayout(body: State, view: Float64Array, out: Float64Array): void;
  flexionDragged(hipX: number, hipY: number, kneeX: number, kneeY: number, x: number, y: number, sign: number): number;
  person(leftDeg: number, rightDeg: number, nearSide: number, sitting: number, aspect: number, out: Float64Array): void;

  movementExample(movement: State): void;
  movementRead(movement: State, text: Uint8Array, length: number): number;
  movementWrite(movement: State, out: Uint8Array, capacity: number): number;
  movementInfo(movement: State, out: Float64Array): void;
  movementText(movement: State, which: number, out: Uint8Array, capacity: number): number;
  movementSetText(movement: State, text: Uint8Array, length: number): number;
  movementSetVersion(movement: State, version: number): void;
  movementPose(movement: State, fraction: number, out: Float64Array): void;
  movementCurve(movement: State, out: Float64Array): void;
  movementWorkSize(count: number): number;
  movementBuild(movement: State, work: Uint8Array, samples: Float64Array, count: number, options: Float64Array, text: Uint8Array, textLength: number, out: Float64Array): number;
  scorerInit(scorer: State, movement: State): number;
  scorerPush(scorer: State, sample: Float64Array, live: Float64Array): number;
  scorerFinish(scorer: State, live: Float64Array): number;
  scorerResult(scorer: State, total: number, out: Float64Array): void;

  csvRead(text: Uint8Array, length: number, rows: Float64Array, capacity: number): number;
  sessionSummary(rows: Float64Array, count: number, work: Float64Array, out: Float64Array): void;
}

/** kg_mobile_kind_t */
export const Kind = {
  stream: 0, link: 1, history: 2, pairer: 3, window: 4, camera: 5, log: 6, board: 7,
  body: 8, movement: 9, scorer: 10, zeroing: 11,
} as const;

/** kg_status_t values the app tells apart. */
export const Status = { ok: 0, size: -2, format: -3, range: -5 } as const;

/** kg_zero_state_t */
export const ZeroState = {
  idle: 0, waiting: 1, send: 2, checking: 3, done: 4, moved: 5, noData: 6, refused: 7,
} as const;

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

/* ------------------------------------------------------------- the figures */

/** kg_camera_event_t */
export const CameraEvent = { off: 0, noNewFrame: 1, noPerson: 2, person: 3 } as const;

/** kg_body_state_t */
export const BodyState = { rest: 0, tracking: 1, hold: 2, return: 3 } as const;

/** Values of kg_side_angles_t in its order: trunk, head, then left and right of each joint. */
export const ANGLES = 14;
/** Place of the left knee in the angles; the right one follows. */
export const ANGLE_KNEE = 4;
/** Place of the left hip in the angles. */
export const ANGLE_HIP = 2;

/** Input of bodyUpdate() and figureUpdate(). */
export const Body = {
  camera: 0, aspect: 1, leftKnee: 2, rightKnee: 3, fromEncoders: 4, hasWorld: 5, fromFront: 6, image: 7, world: 139,
  values: 238,
} as const;

/** Output of bodyUpdate(). */
export const Pose = {
  angles: 0, state: 14, leftSeen: 15, rightSeen: 16, leftCameraKnee: 17, rightCameraKnee: 18, nearSide: 19, values: 20,
} as const;

/** Sizes and angles for figureLayout(). */
export const View = {
  width: 0, height: 1, caption: 2, tagWidth: 3, tagHeight: 4, arcRadius: 5, tagDistance: 6,
  leftKnee: 7, rightKnee: 8, leftCameraKnee: 9, rightCameraKnee: 10, values: 11,
} as const;

/** One leg of the drawing; the points are x, y. */
export const Draw = {
  hip: 0, knee: 2, ankle: 4, heel: 6, toe: 8, cameraAnkle: 10, tag: 12, arcStart: 14, arcEnd: 16,
  arcRadius: 18, arcSweep: 19, angle: 20, known: 21, camera: 22, sign: 23, ticks: 24, tick: 25, values: 101,
} as const;

/** Output of figureLayout(). */
export const Layout = {
  headX: 0, headY: 1, headRadius: 2, front: 3, seat: 4, nearSide: 5, groundY: 6, scale: 7,
  points: 8, legs: 107, values: 309,
} as const;

/** KG_MOBILE_PERSON_VALUES */
export const PERSON_VALUES = 231;

/* --------------------------------------------------------------- movements */

/** kg_knee_source_t */
export const KneeSource = { encoder: 0, camera: 1 } as const;

/** kg_movement_kind_t */
export const MovementKind = { auto: -1, cyclic: 0, hold: 1, single: 2 } as const;

/** kg_movement_legs_t */
export const MovementLegs = { auto: -1, both: 0, left: 1, right: 2 } as const;

/** kg_build_result_t */
export const BuildResult = {
  ok: 0, argument: 1, noAngles: 2, kneeMissing: 3, tooShort: 4, tooLong: 5, nothingMoved: 6, notClosed: 7, notHeld: 8,
  gaps: 9,
} as const;

/** kg_match_t */
export const Match = { notChecked: 0, same: 1, other: 2 } as const;

/** kg_score_part_t */
export const PART_COUNT = 4;

/** kg_advice_kind_t */
export const Advice = {
  good: 0, bendDeeper: 1, bendLess: 2, straighten: 3, slower: 4, faster: 5, leftMore: 6, rightMore: 7, followFigure: 8,
  keepStill: 9, holdLonger: 10, otherMovement: 11, trunkUpright: 12, trunkForward: 13, hipDeeper: 14, goToStart: 15,
  standStill: 16, noData: 17,
} as const;

/** kg_scorer_phase_t */
export const Phase = { waiting: 0, ready: 1, moving: 2, done: 3 } as const;

/** Bits scorerPush() returns. */
export const ScoreEvent = { ready: 1, started: 2, finished: 4, dropped: 8, done: 16 } as const;

/** One moment of a person. */
export const Sample = {
  tMs: 0, leftKnee: 1, rightKnee: 2, leftSource: 3, rightSource: 4, fromCamera: 5, leftSeen: 6, rightSeen: 7,
  angles: 8, values: 22,
} as const;

/** Output of movementInfo(). */
export const Info = {
  kind: 0, legs: 1, kneeSource: 2, fromCamera: 3, leftSeen: 4, rightSeen: 5, version: 6, createdS: 7, target: 8,
  recorded: 9, durationS: 10, holdS: 11, leftMeasured: 12, rightMeasured: 13, leftLow: 14, leftHigh: 15, rightLow: 16,
  rightHigh: 17, values: 18,
} as const;

/** Which text movementText() copies. */
export const MovementText = { id: 0, name: 1, description: 2 } as const;

/** Options and result of movementBuild(). */
export const Build = { createdS: 0, kind: 1, legs: 2, target: 3, holdS: 4, options: 5 } as const;
export const Built = { found: 0, leftOut: 1, zeroDoubtful: 2, missing: 3, values: 4 } as const;

/** Output of scorerPush() and scorerFinish(). */
export const Live = {
  phase: 0, progress: 1, elapsedS: 2, holdS: 3, leftKnee: 4, rightKnee: 5, leftZero: 6, rightZero: 7,
  zeroDoubtful: 8, advice: 9, adviceValue: 10, repetitions: 11, values: 12,
} as const;

/** Output of scorerResult(). */
export const Score = {
  score: 0, points: 1, possible: 5, match: 9, advice: 10, adviceValue: 11, repetitions: 12, target: 13, values: 14,
} as const;

/** KG_MOVEMENT_POINTS, KG_MOVEMENT_MAX_RECORD_S, KG_MOVEMENT_FILE_CAPACITY */
export const MOVEMENT_POINTS = 101;
export const MOVEMENT_MAX_RECORD_S = 180;
/** KG_MOVEMENT_MAX_REPETITIONS, KG_MOVEMENT_MAX_HOLD_S */
export const MOVEMENT_MAX_REPETITIONS = 100;
export const MOVEMENT_MAX_HOLD_S = 600;
export const MOVEMENT_FILE_CAPACITY = 24576;
/** Longest name and description in bytes of UTF-8. */
export const MOVEMENT_NAME_BYTES = 120;
export const MOVEMENT_DESCRIPTION_BYTES = 2000;
/** KG_MOVEMENT_UNCHECKED_LIMIT: highest score without a check by the camera, of 100. */
export const MOVEMENT_UNCHECKED_LIMIT = 60;

/* --------------------------------------------------------- a whole session */

/** Output of sessionSummary(). */
export const Summary = {
  rows: 0, durationS: 1, rateHz: 2, lost: 3, lossPercent: 4, restarts: 5, cameraSide: 6,
  /** For each leg: values, min, max, mean, rom, camera pairs. */
  legs: 7, agreement: 19, values: 29,
} as const;
/** Doubles the work space of sessionSummary() has for each row. */
export const SUMMARY_WORK = 13;
