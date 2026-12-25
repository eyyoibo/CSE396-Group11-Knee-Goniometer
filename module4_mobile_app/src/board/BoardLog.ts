/**
 * @file BoardLog.ts
 * @brief Asks the board for its recordings: list, start, stop, fetch, delete.
 *
 * libkg (kg/board_log.h) does the work: it asks again for what is lost or
 * damaged and gives up when the board stays silent. This class carries the
 * bytes and the clock and turns the events into promises. One request runs at a
 * time; a lost connection ends it with BoardError 'link'.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import {
  Kind, libkg, LogEnd, LogEventKind, LogResult, LOG_EVENT_DATA, LOG_EVENT_VALUES, LOG_IMAGE_BYTES,
  LOG_LINE_BYTES, newState, State,
} from '../../modules/knee-goniometer';
import { TelemetryClient } from '../data/TelemetryClient';
import { Unsubscribe } from '../utils/Emitter';

const POLL_MS = 100;

export interface BoardStatus {
  recording: boolean;
  full: boolean;
  /** Memory in sectors of 4 KB. */
  sectors: number;
  free: number;
  /** Sectors with data that cannot be read. */
  damaged: number;
}

export type BoardRecordingEnd = 'stopped' | 'full' | 'error' | 'interrupted';

export interface BoardRecording {
  id: number;
  /** Random number that tells two recordings with the same id apart. */
  nonce: number;
  sectors: number;
  /** Sectors the board cannot read any more. */
  missing: number;
  samples: number;
  durationMs: number;
  /** null: the board did not know the time and it cannot be derived. */
  startedAt: number | null;
  periodMs: number;
  end: BoardRecordingEnd;
  /** Still being recorded. */
  active: boolean;
}

export interface BoardList {
  status: BoardStatus;
  recordings: BoardRecording[];
}

export type BoardErrorReason =
  | 'link' | 'oldFirmware' | 'silent' | 'busy' | 'full' | 'notFound' | 'checksum' | 'flash' | 'refused' | 'cancelled';

const MESSAGES: Record<BoardErrorReason, string> = {
  link: 'The connection to the device was lost. Nothing is lost on the device.',
  oldFirmware: 'This device does not answer: its firmware cannot record on its own yet. Install the current firmware to use this.',
  silent: 'The device stopped answering. Nothing is lost on the device; try again.',
  busy: 'The device is recording or busy. Stop the recording first.',
  full: 'The memory of the device is full. Fetch recordings and let the device delete them.',
  notFound: 'The device no longer has this recording. Read the list again.',
  checksum: 'The copy and the recording on the device differ, so the device deleted nothing. Fetch it again.',
  flash: 'The device cannot use its memory for recordings.',
  refused: 'The device refused the request.',
  cancelled: 'Stopped. What was fetched stays on the phone.',
};

export class BoardError extends Error {
  constructor(readonly reason: BoardErrorReason) {
    super(MESSAGES[reason]);
    this.name = 'BoardError';
  }
}

function reasonOf(result: number, silent: boolean): BoardErrorReason {
  switch (result) {
    case LogResult.busy: return 'busy';
    case LogResult.full: return 'full';
    case LogResult.notFound: return 'notFound';
    case LogResult.checksum: return 'checksum';
    case LogResult.flash: return 'flash';
    case LogResult.timeout: return silent ? 'oldFirmware' : 'silent';
    default: return 'refused';
  }
}

const ENDS: Record<number, BoardRecordingEnd> = {
  [LogEnd.none]: 'interrupted', [LogEnd.user]: 'stopped', [LogEnd.full]: 'full', [LogEnd.error]: 'error',
};

/** The order is that of the enums in cpp/kg_mobile.h. */
function readStatus(v: Float64Array): BoardStatus {
  const flags = v[1];
  return { recording: (flags & 1) !== 0, full: (flags & 2) !== 0, sectors: v[6], free: v[7], damaged: v[8] };
}

function readRecording(v: Float64Array): BoardRecording {
  return {
    id: v[0],
    nonce: v[1],
    sectors: v[2],
    missing: v[3],
    samples: v[4],
    durationMs: v[5],
    startedAt: v[6] > 0 ? v[6] : null,
    periodMs: v[7],
    end: ENDS[v[8]] ?? 'interrupted',
    active: v[9] !== 0,
  };
}

interface Request {
  resolve: () => void;
  reject: (error: BoardError) => void;
  onEvent: (kind: number, values: Float64Array) => void;
}

export class BoardLog {
  private readonly state: State = newState(Kind.log);

  private readonly event = new Float64Array(LOG_EVENT_VALUES);

  private readonly image = new Uint8Array(LOG_IMAGE_BYTES);

  private readonly line = new Uint8Array(LOG_LINE_BYTES);

  private request: Request | null = null;

  private timer: ReturnType<typeof setInterval> | null = null;

  private readonly subscriptions: Unsubscribe[];

  constructor(private readonly client: TelemetryClient) {
    libkg.logInit(this.state);
    this.subscriptions = [
      client.onBytes((chunk) => this.receive(chunk)),
      client.onStateChange((state) => {
        if (state !== 'CONNECTED') {
          libkg.logInit(this.state);
          this.finish(new BoardError('link'));
        }
      }),
    ];
  }

  get busy(): boolean {
    return this.request !== null;
  }

  /** Tells the board the time, so that it can date its recordings. */
  setTime(epochMs: number): Promise<void> {
    return this.ask('T', epochMs);
  }

  async list(): Promise<BoardList> {
    let status: BoardStatus | null = null;
    let recordings: BoardRecording[] = [];
    await this.ask('L', 0, 0, 0, 0, (kind, values) => {
      if (kind === LogEventKind.status) {
        status = readStatus(values);
        recordings = [];
      } else if (kind === LogEventKind.recording) {
        recordings.push(readRecording(values));
      }
    });
    if (status === null) {
      throw new BoardError('refused');
    }
    return { status, recordings };
  }

  start(): Promise<void> {
    return this.ask('B');
  }

  stop(): Promise<void> {
    return this.ask('E');
  }

  /**
   * Fetches the sectors from `first` on, in order. An unreadable one comes as an
   * empty array. The bytes are a copy and stay valid.
   */
  fetch(recording: BoardRecording, first: number, onSector: (index: number, image: Uint8Array) => void): Promise<void> {
    return this.ask('Q', recording.id, recording.nonce, first, recording.sectors, (kind, values) => {
      if (kind === LogEventKind.sector) {
        onSector(values[0], this.image.slice(0, values[1]));
      }
    });
  }

  /** The board deletes it only if `checksum` is that of the whole recording. */
  remove(id: number, checksum: number): Promise<void> {
    return this.ask('X', id, checksum);
  }

  /** Ends a running fetch. */
  cancel(): void {
    if (this.request !== null) {
      libkg.logRequest(this.state, 0, 0, 0, 0, 0);
      this.poll(); // tells the board
      this.finish(new BoardError('cancelled'));
    }
  }

  dispose(): void {
    this.cancel();
    this.subscriptions.forEach((unsubscribe) => unsubscribe());
  }

  private ask(letter: string, a = 0, b = 0, first = 0, total = 0, onEvent: Request['onEvent'] = () => {}): Promise<void> {
    if (this.client.getState() !== 'CONNECTED') {
      return Promise.reject(new BoardError('link'));
    }
    if (this.request !== null || libkg.logRequest(this.state, letter.charCodeAt(0), a, b, first, total) === 0) {
      return Promise.reject(new BoardError('busy'));
    }
    return new Promise((resolve, reject) => {
      this.request = { resolve, reject, onEvent };
      this.timer = setInterval(() => this.poll(), POLL_MS);
      this.poll();
    });
  }

  private poll(): void {
    const length = libkg.logPoll(this.state, Date.now(), this.line, this.line.length, this.event);
    if (length > 0) {
      const text = String.fromCharCode(...this.line.subarray(0, length));
      this.client.sendText(text).catch(() => {
        // The state change or the silence of the board ends the request.
      });
    }
    this.handleEvent();
  }

  private receive(chunk: Uint8Array): void {
    let at = 0;
    while (this.request !== null && at < chunk.length) {
      at += libkg.logFeed(this.state, chunk, at, chunk.length, Date.now(), this.event, this.image);
      this.handleEvent();
    }
  }

  private handleEvent(): void {
    const [kind, , result, silent] = this.event;
    const { request } = this;
    if (request === null || kind === LogEventKind.none) {
      return;
    }
    if (kind === LogEventKind.failed || (kind === LogEventKind.answer && result !== LogResult.ok)) {
      this.finish(new BoardError(reasonOf(result, silent !== 0)));
      return;
    }
    request.onEvent(kind, this.event.subarray(LOG_EVENT_DATA));
    if (kind === LogEventKind.listEnd || kind === LogEventKind.fetchEnd || kind === LogEventKind.answer) {
      this.finish(null);
    }
  }

  private finish(error: BoardError | null): void {
    const { request } = this;
    if (this.timer !== null) {
      clearInterval(this.timer);
      this.timer = null;
    }
    this.request = null;
    if (error === null) {
      request?.resolve();
    } else {
      request?.reject(error);
    }
  }
}
