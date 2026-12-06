/**
 * @file MockEsp32Source.ts
 * @brief Mock ESP32 goniometer that runs without hardware.
 *
 * Mimics the firmware behavior (telemetry_packet.h):
 *  - After connecting it is IDLE and sends nothing.
 *  - On 'S' it sends real 28-byte packets (with CRC) at 50 Hz.
 *  - On 'P' it stops sending.
 *  - On 'Z' it zeroes the encoder counts at the current position.
 * Packets are split into arbitrary chunks, as over Bluetooth.
 * Packet loss and corruption can be simulated (for tests and demos).
 */

import { Command, DEG_PER_COUNT, TX_PERIOD_MS } from '../config/protocol';
import { isCommand } from '../protocol/command';
import { encodePacket } from '../protocol/packet';
import { Emitter } from '../utils/Emitter';
import { ConnectionState, DataSource } from './DataSource';
import { DEFAULT_MOTION, MotionProfile, simulateKneeAngles } from './motion';

export interface MockEsp32Options {
  motion?: MotionProfile;
  /** If true, starts streaming right after connecting (like the old firmware). */
  autoStart?: boolean;
  /** Connection delay (ms), so the UI can show the "connecting" state. */
  connectDelayMs?: number;
  /** Fraction of packets dropped before sending (0..1). */
  packetLossRate?: number;
  /** Fraction of packets with one corrupted byte (0..1). */
  corruptionRate?: number;
  /** Random number generator; replaced in tests for deterministic results. */
  random?: () => number;
}

export class MockEsp32Source implements DataSource {
  readonly kind = 'mock' as const;

  private state: ConnectionState = 'DISCONNECTED';

  private streaming = false;

  private timer: ReturnType<typeof setInterval> | null = null;

  private bootTime = 0;

  /** Squat clock. Stays unset until the first Start, so the knee begins straight. */
  private motionStart: number | null = null;

  private sequence = 0;

  /** Raw counts stored on the Z command (zero reference). */
  private leftZeroCount = 0;

  private rightZeroCount = 0;

  private readonly options: Required<MockEsp32Options>;

  private readonly dataEmitter = new Emitter<Uint8Array>();

  private readonly stateEmitter = new Emitter<ConnectionState>();

  constructor(options: MockEsp32Options = {}) {
    this.options = {
      motion: DEFAULT_MOTION,
      autoStart: false,
      connectDelayMs: 300,
      packetLossRate: 0,
      corruptionRate: 0,
      random: Math.random,
      ...options,
    };
  }

  getState(): ConnectionState {
    return this.state;
  }

  isStreaming(): boolean {
    return this.streaming;
  }

  async connect(): Promise<void> {
    if (this.state === 'CONNECTED' || this.state === 'CONNECTING') {
      return;
    }
    this.setState('CONNECTING');
    if (this.options.connectDelayMs > 0) {
      await new Promise((resolve) => {
        setTimeout(resolve, this.options.connectDelayMs);
      });
    }
    this.bootTime = Date.now();
    this.motionStart = null;
    this.sequence = 0;
    this.leftZeroCount = 0;
    this.rightZeroCount = 0;
    this.setState('CONNECTED');
    if (this.options.autoStart) {
      this.startStreaming();
    }
  }

  async disconnect(): Promise<void> {
    this.stopStreaming();
    this.setState('DISCONNECTED');
  }

  async write(bytes: Uint8Array): Promise<void> {
    if (this.state !== 'CONNECTED') {
      throw new Error('Device is not connected.');
    }
    // Like the firmware, treat each byte as a separate command; \r, \n etc. are ignored.
    bytes.forEach((byte) => {
      const ch = String.fromCharCode(byte);
      if (isCommand(ch)) {
        this.handleCommand(ch);
      }
    });
  }

  onData(listener: (chunk: Uint8Array) => void) {
    return this.dataEmitter.subscribe(listener);
  }

  onStateChange(listener: (state: ConnectionState) => void) {
    return this.stateEmitter.subscribe(listener);
  }

  private handleCommand(command: Command): void {
    switch (command) {
      case 'Z': {
        const raw = this.readRawCounts();
        this.leftZeroCount = raw.left;
        this.rightZeroCount = raw.right;
        break;
      }
      case 'S':
        this.startStreaming();
        break;
      case 'P':
        this.stopStreaming();
        break;
      default:
        break;
    }
  }

  private startStreaming(): void {
    if (this.streaming) {
      return;
    }
    this.streaming = true;
    if (this.motionStart === null) {
      this.motionStart = Date.now();
    }
    this.timer = setInterval(() => this.tick(), TX_PERIOD_MS);
  }

  private stopStreaming(): void {
    this.streaming = false;
    if (this.timer !== null) {
      clearInterval(this.timer);
      this.timer = null;
    }
  }

  /** Raw encoder counts for the simulated true knee angle. */
  private readRawCounts(): { left: number; right: number } {
    const elapsed = this.motionStart === null ? 0 : Date.now() - this.motionStart;
    const angles = simulateKneeAngles(
      elapsed,
      this.options.motion,
      this.options.random,
    );
    return {
      left: Math.round(angles.left / DEG_PER_COUNT),
      right: Math.round(angles.right / DEG_PER_COUNT),
    };
  }

  private tick(): void {
    const { random, packetLossRate, corruptionRate } = this.options;
    const raw = this.readRawCounts();
    const leftCount = raw.left - this.leftZeroCount;
    const rightCount = raw.right - this.rightZeroCount;

    const sequenceNumber = this.sequence;
    this.sequence += 1;

    // Lost packet: the sequence number advances but nothing is sent.
    if (random() < packetLossRate) {
      return;
    }

    const packet = encodePacket({
      sequenceNumber,
      timestampMs: Date.now() - this.bootTime,
      leftCount,
      rightCount,
      leftAngle: leftCount * DEG_PER_COUNT,
      rightAngle: rightCount * DEG_PER_COUNT,
    });

    if (random() < corruptionRate) {
      const index = 2 + Math.floor(random() * (packet.length - 2));
      packet[index] ^= 0xff;
    }

    // Bluetooth data ignores packet boundaries: split the packet in two.
    const split = 1 + Math.floor(random() * (packet.length - 1));
    this.dataEmitter.emit(packet.subarray(0, split));
    this.dataEmitter.emit(packet.subarray(split));
  }

  private setState(state: ConnectionState): void {
    this.state = state;
    this.stateEmitter.emit(state);
  }
}
