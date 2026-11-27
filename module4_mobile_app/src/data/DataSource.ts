/**
 * @file DataSource.ts
 * @brief Uygulamanin ESP32 ile konustugu ortak arayuz.
 *
 * Bir veri kaynagi yalnizca ham bayt tasir: gelen baytlari yayinlar ve
 * komut baytlarini gonderir. Paket ayristirma TelemetryClient'ta yapilir;
 * boylece sahte kaynak ile gercek Bluetooth kaynagi ayni yoldan gecer.
 */

import { Unsubscribe } from '../utils/Emitter';

export type ConnectionState = 'DISCONNECTED' | 'SCANNING' | 'CONNECTING' | 'CONNECTED';

export type DataSourceKind = 'mock' | 'bluetooth';

export interface DataSource {
  readonly kind: DataSourceKind;

  getState(): ConnectionState;

  connect(): Promise<void>;

  disconnect(): Promise<void>;

  /** Ham baytlari cihaza yazar. Bagli degilse hata firlatir. */
  write(bytes: Uint8Array): Promise<void>;

  /** Cihazdan gelen ham bayt parcalarini dinler. */
  onData(listener: (chunk: Uint8Array) => void): Unsubscribe;

  onStateChange(listener: (state: ConnectionState) => void): Unsubscribe;
}
