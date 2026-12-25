/**
 * @file SimulatedBoard.ts
 * @brief The recording memory of the simulated ESP32.
 *
 * Storage, answers and frames are the firmware's own C code (libkg) on 96 KB of
 * memory instead of the flash. It is created with the first command, so the
 * simulator costs nothing extra until somebody asks for recordings.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Kind, libkg, LOG_FRAME_BYTES, newState, State } from '../../modules/knee-goniometer';
import { DeviceSettings } from '../protocol/deviceCommands';

const SAMPLE_MS = 20;
/** Three frames every 10 ms, about the speed of Bluetooth SPP. */
const SEND_MS = 10;
const FRAMES_PER_TICK = 3;

export interface SimulatedBoardOptions {
  readCounts: () => { left: number; right: number };
  settings: () => DeviceSettings & { leftZero: number; rightZero: number };
  send: (bytes: Uint8Array) => void;
  random: () => number;
  /** Fraction of frames that get lost (0..1). */
  lossRate: number;
}

export class SimulatedBoard {
  private state: State | null = null;

  private readonly bootTime = Date.now();

  private readonly frame = new Uint8Array(LOG_FRAME_BYTES);

  private sampler: ReturnType<typeof setInterval> | null = null;

  private sender: ReturnType<typeof setInterval> | null = null;

  constructor(private readonly options: SimulatedBoardOptions) {}

  get isRecording(): boolean {
    return this.sampler !== null;
  }

  /** A received line. Returns false if it is not one about recordings. */
  command(line: string): boolean {
    if (!/^[LBEQXT]/.test(line)) {
      return false;
    }
    if (this.state === null) {
      this.state = newState(Kind.board);
      libkg.boardInit(this.state, 0);
      this.settingsChanged();
    }
    const bytes = Uint8Array.from(line, (ch) => ch.charCodeAt(0));
    const nonce = Math.floor(this.options.random() * 0xffffffff);
    libkg.boardCommand(this.state, bytes, bytes.length, this.uptime(), nonce);
    if (line[0] === 'B' || line[0] === 'E') {
      this.sample(); // also tells whether it is recording now
    }
    if (this.sender === null) {
      this.sender = setInterval(() => this.sendFrames(), SEND_MS);
    }
    return true;
  }

  settingsChanged(): void {
    if (this.state !== null) {
      const s = this.options.settings();
      libkg.boardSettings(this.state, s.leftZero, s.rightZero, s.leftDirection, s.rightDirection, s.ratio, s.clamp ? 1 : 0);
    }
  }

  /** The phone is gone; a running recording goes on. */
  disconnect(): void {
    if (this.sender !== null) {
      clearInterval(this.sender);
      this.sender = null;
    }
    if (this.state !== null) {
      libkg.boardDisconnect(this.state);
    }
  }

  private uptime(): number {
    return Date.now() - this.bootTime;
  }

  private sample(): void {
    const { left, right } = this.options.readCounts();
    const recording = this.state !== null && libkg.boardSample(this.state, this.uptime(), left, right) === 1;
    if (recording && this.sampler === null) {
      this.sampler = setInterval(() => this.sample(), SAMPLE_MS);
    } else if (!recording && this.sampler !== null) {
      clearInterval(this.sampler);
      this.sampler = null;
    }
  }

  private sendFrames(): void {
    for (let i = 0; i < FRAMES_PER_TICK && this.state !== null && this.sender !== null; i += 1) {
      const length = libkg.boardPoll(this.state, this.uptime(), this.frame);
      if (length === 0) {
        clearInterval(this.sender);
        this.sender = null;
      } else if (this.options.random() >= this.options.lossRate) {
        this.options.send(this.frame.slice(0, length));
      }
    }
  }
}
