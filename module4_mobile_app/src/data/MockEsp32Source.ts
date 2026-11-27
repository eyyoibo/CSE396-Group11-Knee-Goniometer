/**
 * @file MockEsp32Source.ts
 * @brief Donanim olmadan calisan sahte ESP32 gonyometre.
 *
 * Firmware'in (telemetry_packet.h) davranisini taklit eder:
 *  - Baglaninca BOSTA (IDLE) durumdadir, veri gondermez.
 *  - 'S' gelince 50 Hz'de gercek 28 baytlik paket (CRC'li) gonderir.
 *  - 'P' gelince gondermeyi durdurur.
 *  - 'Z' gelince enkoder sayaclarini mevcut konumda sifirlar.
 * Paketler Bluetooth'taki gibi rastgele parcalara bolunerek iletilir.
 * Istenirse paket kaybi ve bozulma da uretilebilir (test ve demo icin).
 */

import { Command, DEG_PER_COUNT, TX_PERIOD_MS } from '../config/protocol';
import { isCommand } from '../protocol/command';
import { encodePacket } from '../protocol/packet';
import { Emitter } from '../utils/Emitter';
import { ConnectionState, DataSource } from './DataSource';
import { DEFAULT_MOTION, MotionProfile, simulateKneeAngles } from './motion';

export interface MockEsp32Options {
  motion?: MotionProfile;
  /** true ise baglanir baglanmaz akisa baslar (eski firmware gibi). */
  autoStart?: boolean;
  /** Baglanma suresi (ms); arayuzdeki "baglaniyor" durumunu gostermek icin. */
  connectDelayMs?: number;
  /** Gonderilmeden atilan paket orani (0..1). */
  packetLossRate?: number;
  /** Bir baytı bozulan paket orani (0..1). */
  corruptionRate?: number;
  /** Rastgele sayi ureteci; testlerde deterministik sonuc icin degistirilir. */
  random?: () => number;
}

export class MockEsp32Source implements DataSource {
  readonly kind = 'mock' as const;

  private state: ConnectionState = 'DISCONNECTED';

  private streaming = false;

  private timer: ReturnType<typeof setInterval> | null = null;

  private bootTime = 0;

  private sequence = 0;

  /** Z komutunda kaydedilen ham sayimlar (sifir referansi). */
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
      throw new Error('Cihaz bagli degil.');
    }
    // Firmware gibi her bayti ayri bir komut olarak isle; \r, \n vb. yok sayilir.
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
    this.timer = setInterval(() => this.tick(), TX_PERIOD_MS);
  }

  private stopStreaming(): void {
    this.streaming = false;
    if (this.timer !== null) {
      clearInterval(this.timer);
      this.timer = null;
    }
  }

  /** Simule edilen gercek diz acisinin enkoder ham sayimlari. */
  private readRawCounts(): { left: number; right: number } {
    const angles = simulateKneeAngles(
      Date.now() - this.bootTime,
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

    // Kayip paket: sira numarasi ilerler ama paket gonderilmez.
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

    // Bluetooth verisi paket sinirlarina uymaz: paketi iki parcaya bol.
    const split = 1 + Math.floor(random() * (packet.length - 1));
    this.dataEmitter.emit(packet.subarray(0, split));
    this.dataEmitter.emit(packet.subarray(split));
  }

  private setState(state: ConnectionState): void {
    this.state = state;
    this.stateEmitter.emit(state);
  }
}
