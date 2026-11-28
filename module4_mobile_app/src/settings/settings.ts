/**
 * @file settings.ts
 * @brief User settings: model, defaults and validation of stored values.
 */

import { DataSourceKind } from '../data/DataSource';

export type AngleUnit = 'deg' | 'rad';

export interface SavedDevice {
  name: string;
  address: string;
}

export interface AppSettings {
  /** On launch, connect to lastDevice automatically (Bluetooth only). */
  autoConnect: boolean;
  /** Unit for numeric angle read-outs. Gauge scale, chart and CSV stay in degrees. */
  angleUnit: AngleUnit;
  /** Data source chosen last time; restored on launch. */
  lastSourceKind: DataSourceKind;
  /** Bluetooth device chosen last time. */
  lastDevice: SavedDevice | null;
}

export const DEFAULT_SETTINGS: AppSettings = {
  autoConnect: false,
  angleUnit: 'deg',
  lastSourceKind: 'mock',
  lastDevice: null,
};

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === 'object' && value !== null && !Array.isArray(value);

/**
 * Builds valid settings from whatever was stored: unknown or malformed fields
 * fall back to the defaults, so an old or corrupt file never breaks the app.
 */
export function sanitizeSettings(raw: unknown): AppSettings {
  if (!isRecord(raw)) {
    return { ...DEFAULT_SETTINGS };
  }
  const device = raw.lastDevice;
  const lastDevice = isRecord(device)
    && typeof device.name === 'string'
    && typeof device.address === 'string'
    ? { name: device.name, address: device.address }
    : null;
  return {
    autoConnect: typeof raw.autoConnect === 'boolean' ? raw.autoConnect : DEFAULT_SETTINGS.autoConnect,
    angleUnit: raw.angleUnit === 'rad' || raw.angleUnit === 'deg' ? raw.angleUnit : DEFAULT_SETTINGS.angleUnit,
    lastSourceKind: raw.lastSourceKind === 'bluetooth' || raw.lastSourceKind === 'mock'
      ? raw.lastSourceKind
      : DEFAULT_SETTINGS.lastSourceKind,
    lastDevice,
  };
}
