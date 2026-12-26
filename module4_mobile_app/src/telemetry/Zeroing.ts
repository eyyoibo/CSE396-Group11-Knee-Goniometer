/**
 * @file Zeroing.ts
 * @brief Setting the zero of both encoders: libkg waits until the knees keep still,
 *        says when to send 'Z' and checks that both read 0 (core/include/kg/zeroing.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Kind, libkg, newState, ZeroState } from '../../modules/knee-goniometer';
import type { TelemetryData } from '../protocol/packet';

export interface DeviceNotice {
  tone: 'info' | 'ok' | 'warn' | 'bad';
  text: string;
}

/** What the desktop program says (MainWindow::followZeroing). */
export const ZERO_NOTICE = {
  waiting: { tone: 'info', text: 'Setting zero: stand still with both knees straight...' },
  done: { tone: 'ok', text: 'Zero set. Both knees read 0 degrees.' },
  cancelled: { tone: 'info', text: 'The zero was not changed.' },
  moved: {
    tone: 'warn',
    text: 'The zero was not changed, because a knee moved. Stand still for a second with both knees straight and '
      + 'press Zero again.',
  },
  noData: {
    tone: 'warn', text: 'The zero was not changed, because the board sends no angles. Check the connection.',
  },
  refused: {
    tone: 'bad',
    text: 'The board does not read 0 degrees after setting the zero. Stand still and press Zero again.',
  },
} as const satisfies Record<string, DeviceNotice>;

export class Zeroing {
  private readonly state = newState(Kind.zeroing);

  private running = false;

  get active(): boolean {
    return this.running;
  }

  start(nowMs: number): void {
    libkg.zeroingStart(this.state, nowMs);
    this.running = true;
  }

  cancel(): void {
    this.running = false;
  }

  /** Takes one packet; returns a ZeroState. On `send` the caller sends 'Z'. */
  packet(p: TelemetryData, nowMs: number): number {
    return this.follow(libkg.zeroingPacket(this.state, nowMs, p.leftCount, p.rightCount, p.leftAngle, p.rightAngle));
  }

  /** Ends the waiting when nothing arrives; call it a few times per second. */
  tick(nowMs: number): number {
    return this.follow(libkg.zeroingTick(this.state, nowMs));
  }

  private follow(state: number): number {
    this.running = state === ZeroState.waiting || state === ZeroState.send || state === ZeroState.checking;
    return state;
  }
}
