/**
 * @file MockEsp32Source.ts
 * @brief Mock ESP32 goniometer that runs without hardware.
 *
 * Mimics the firmware behavior (telemetry_packet.h):
 *  - After connecting it is IDLE and sends nothing.
 *  - On 'S' it sends real 28-byte packets (with CRC) at 50 Hz.
 *  - On 'P' it stops sending.
 *  - On 'Z' it zeroes the encoder counts at the current position.
 *  - Line commands R / F / G / D / C change the stream rate, brace ratio,
 *    counting direction and clamping exactly like the firmware does
 *    (the glitch filter is accepted but has no effect: there is no pulse train).
 *  - It records on its own memory (SimulatedBoard), also while disconnected.
 * Packets are split into arbitrary chunks, as over Bluetooth.
 * Packet loss and corruption can be simulated (for tests and demos).
 */

import { Command, DEG_PER_COUNT } from '../config/protocol';
import { isCommand } from '../protocol/command';
import { DEFAULT_DEVICE_SETTINGS, DeviceSettings, parseLine } from '../protocol/deviceCommands';
import { encodePacket } from '../protocol/packet';
import { Emitter } from '../utils/Emitter';
import { ConnectionState, DataSource } from './DataSource';
import { DEFAULT_MOTION, MotionProfile, simulateKneeAngles } from './motion';
import { SimulatedBoard } from './SimulatedBoard';

/** Line buffer size of the firmware (CONFIG_LINE_MAX): at most 31 characters per settings line. */
const CONFIG_LINE_MAX = 32;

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
  /** false: old firmware, which cannot record on its own. */
  recordsItself?: boolean;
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

  /** Time of the squat clock from which the person stands still. */
  private standFrom = Number.POSITIVE_INFINITY;

  private sequence = 0;

  /** Raw counts stored on the Z command (zero reference). */
  private leftZeroCount = 0;

  private rightZeroCount = 0;

  /** Live firmware settings, reset to the config.h defaults on every connect. */
  private settings: DeviceSettings = { ...DEFAULT_DEVICE_SETTINGS };

  /** Bytes of a line command received so far. */
  private lineBuffer = '';

  private lineOverflow = false;

  /** Knee angle held by dragging the figure (simulator only); null = squat motion. */
  private manualKnee: number | null = null;

  /** Memory of the device; unlike the connection it outlives a disconnect. */
  private readonly board: SimulatedBoard;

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
      recordsItself: true,
      random: Math.random,
      ...options,
    };
    this.board = new SimulatedBoard({
      readCounts: () => this.readRawCounts(),
      settings: () => ({ ...this.settings, leftZero: this.leftZeroCount, rightZero: this.rightZeroCount }),
      send: (bytes) => this.dataEmitter.emit(bytes),
      random: this.options.random,
      lossRate: this.options.packetLossRate,
    });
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
    if (!this.board.isRecording) {
      this.motionStart = null;
      this.standFrom = Number.POSITIVE_INFINITY;
    }
    this.sequence = 0;
    this.leftZeroCount = 0;
    this.rightZeroCount = 0;
    this.settings = { ...DEFAULT_DEVICE_SETTINGS };
    this.lineBuffer = '';
    this.lineOverflow = false;
    this.board.settingsChanged();
    this.setState('CONNECTED');
    if (this.options.autoStart) {
      this.startStreaming();
    }
  }

  async disconnect(): Promise<void> {
    this.stopStreaming();
    this.board.disconnect();
    this.setState('DISCONNECTED');
  }

  async write(bytes: Uint8Array): Promise<void> {
    if (this.state !== 'CONNECTED') {
      throw new Error('Device is not connected.');
    }
    bytes.forEach((byte) => this.feedByte(byte));
  }

  /**
   * Byte demultiplexer of the firmware (feed_command_byte in main.c):
   * Z / S / P act at once; other printable bytes collect into a line that
   * CR or LF hands to the settings parser. Over-long lines are dropped.
   */
  private feedByte(byte: number): void {
    if (byte === 0x0a || byte === 0x0d) {
      if (!this.lineOverflow && this.lineBuffer.length > 0) {
        this.handleLine(this.lineBuffer);
      }
      this.lineBuffer = '';
      this.lineOverflow = false;
      return;
    }
    const ch = String.fromCharCode(byte);
    if (isCommand(ch)) {
      this.handleCommand(ch);
      return;
    }
    if (byte < 0x20 || byte > 0x7e) {
      return;
    }
    if (this.lineBuffer.length + 1 >= CONFIG_LINE_MAX) {
      this.lineOverflow = true;
      return;
    }
    this.lineBuffer += ch;
  }

  /** Applies one R / F / G / D / C line; invalid lines are ignored like the firmware does. */
  private handleLine(line: string): void {
    if (this.options.recordsItself && this.board.command(line)) {
      if (this.board.isRecording && this.motionStart === null) {
        this.motionStart = Date.now();
      }
      return;
    }
    const parsed = parseLine(line);
    if (parsed === null) {
      return;
    }
    switch (parsed.letter) {
      case 'R':
        this.settings = { ...this.settings, rateHz: parsed.value };
        if (this.streaming) {
          this.restartTimer();
        }
        break;
      case 'F':
        this.settings = { ...this.settings, filterNs: parsed.value };
        break;
      case 'G':
        this.settings = { ...this.settings, ratio: parsed.value };
        break;
      case 'D':
        this.settings = { ...this.settings, leftDirection: parsed.value[0], rightDirection: parsed.value[1] };
        break;
      case 'C':
        this.settings = { ...this.settings, clamp: parsed.value };
        break;
      default:
        break;
    }
    this.board.settingsChanged();
  }

  /** Settings the simulated firmware runs with now. */
  getDeviceSettings(): DeviceSettings {
    return { ...this.settings };
  }

  /**
   * Holds both simulated knees at `angleDeg` (0-150, dragging the 2D figure),
   * or returns to the squat motion with null.
   */
  setManualKnee(angleDeg: number | null): void {
    this.manualKnee = angleDeg === null || !Number.isFinite(angleDeg) ? null : Math.max(0, Math.min(150, angleDeg));
  }

  /** Finishes the squat and stands still, or goes on with the next one. */
  setStanding(standing: boolean): void {
    const { periodMs } = this.options.motion;
    const elapsed = this.motionStart === null ? 0 : Date.now() - this.motionStart;
    if (standing && this.standFrom === Number.POSITIVE_INFINITY) {
      // A squat that has hardly begun is not finished first.
      this.standFrom = Math.max(0, Math.ceil(elapsed / periodMs - 0.05)) * periodMs;
    } else if (!standing && this.standFrom !== Number.POSITIVE_INFINITY) {
      if (this.motionStart !== null) {
        this.motionStart += Math.max(0, elapsed - this.standFrom);
      }
      this.standFrom = Number.POSITIVE_INFINITY;
    }
  }

  getManualKnee(): number | null {
    return this.manualKnee;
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
        this.board.settingsChanged();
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
    this.restartTimer();
  }

  private restartTimer(): void {
    if (this.timer !== null) {
      clearInterval(this.timer);
    }
    this.timer = setInterval(() => this.tick(), 1000 / this.settings.rateHz);
  }

  private stopStreaming(): void {
    this.streaming = false;
    if (this.timer !== null) {
      clearInterval(this.timer);
      this.timer = null;
    }
  }

  /**
   * Raw encoder counts for the simulated true knee angle. The simulated brace
   * is a 1:1 hinge, so the shaft turns by the knee angle; the firmware's
   * ratio (G) and direction (D) settings are applied to these counts later.
   */
  private readRawCounts(): { left: number; right: number } {
    if (this.manualKnee !== null) {
      const raw = Math.round(this.manualKnee / DEG_PER_COUNT);
      return { left: raw, right: raw };
    }
    const elapsed = this.motionStart === null ? 0 : Date.now() - this.motionStart;
    const angles = simulateKneeAngles(
      elapsed,
      this.options.motion,
      this.options.random,
      this.standFrom,
    );
    return {
      left: Math.round(angles.left / DEG_PER_COUNT),
      right: Math.round(angles.right / DEG_PER_COUNT),
    };
  }

  /** Transmitted angle for a count, as the firmware computes it. */
  private countToAngle(count: number): number {
    const angle = count * DEG_PER_COUNT * this.settings.ratio;
    return this.settings.clamp ? Math.max(0, Math.min(180, angle)) : angle;
  }

  private tick(): void {
    const { random, packetLossRate, corruptionRate } = this.options;
    const raw = this.readRawCounts();
    const leftCount = this.settings.leftDirection * (raw.left - this.leftZeroCount);
    const rightCount = this.settings.rightDirection * (raw.right - this.rightZeroCount);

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
      leftAngle: this.countToAngle(leftCount),
      rightAngle: this.countToAngle(rightCount),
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
