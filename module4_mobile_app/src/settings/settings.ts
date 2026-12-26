/**
 * @file settings.ts
 * @brief User settings: model, defaults and validation of stored values.
 */

import { DataSourceKind } from '../data/DataSource';
import { Smoothing } from '../pose/filters';
import { DEFAULT_DEVICE_SETTINGS, DeviceSettings, validateSettings } from '../protocol/deviceCommands';

export type AngleUnit = 'deg' | 'rad';
export type FigureKind = '2d' | '3d';

export interface SavedDevice {
  name: string;
  address: string;
}

export interface AppSettings {
  /** On launch, connect to lastDevice automatically (Bluetooth only). */
  autoConnect: boolean;
  /** Unit for numeric angle read-outs. Charts, the simulations and CSV files stay in degrees. */
  angleUnit: AngleUnit;
  /** Data source chosen last time; restored on launch. */
  lastSourceKind: DataSourceKind;
  /** Bluetooth device chosen last time. */
  lastDevice: SavedDevice | null;
  /** The person who is measured: id and code of the profile, null and '' = anonymous. */
  profileId: string | null;
  subject: string;
  /** Movement task for the next recording (file name, History). */
  task: string;
  /** Last values typed into the device settings panel. */
  device: DeviceSettings;
  camera: CameraSettings;
  /** The person sits on a stool: resting pose of the figures and the simulated person. */
  sitting: boolean;
  /** The figure on the Camera tab: lines or the body model. */
  figure: FigureKind;
  /** The figures are seen from the front instead of from the side. */
  fromFront: boolean;
}

export type CameraFacing = 'environment' | 'user';
export type PoseModel = 'lite' | 'full';
export type LegMode = 'auto' | 'left' | 'right';
export type MetricsOn = 'raw' | 'smoothed';

/** Camera options (Module 2's camera panel). */
export interface CameraSettings {
  facing: CameraFacing;
  /** MediaPipe Pose model: lite is faster on phones, full is more accurate. */
  model: PoseModel;
  /** Measured leg; auto = the leg facing the camera. */
  legMode: LegMode;
  smoothing: Smoothing;
  /** Camera delay compensation (ms); camera samples are moved this much earlier. */
  latencyMs: number;
  /** MAE / RMSE from the raw camera angle (true accuracy) or the smoothed one. */
  metricsOn: MetricsOn;
  /** The 3D / 2D figures take the knee bend from the encoder when it streams. */
  kneesFromEncoder: boolean;
}

export const LATENCY_MAX_MS = 300;

export const DEFAULT_CAMERA_SETTINGS: CameraSettings = {
  facing: 'environment',
  model: 'lite',
  legMode: 'auto',
  smoothing: 'medium',
  latencyMs: 40,
  metricsOn: 'raw',
  kneesFromEncoder: true,
};

export const DEFAULT_SETTINGS: AppSettings = {
  autoConnect: false,
  angleUnit: 'deg',
  lastSourceKind: 'mock',
  lastDevice: null,
  profileId: null,
  subject: '',
  task: '',
  device: { ...DEFAULT_DEVICE_SETTINGS },
  camera: { ...DEFAULT_CAMERA_SETTINGS },
  sitting: false,
  figure: '3d',
  fromFront: false,
};

const pick = <T extends string>(value: unknown, allowed: readonly T[], fallback: T): T => (
  typeof value === 'string' && (allowed as readonly string[]).includes(value) ? (value as T) : fallback
);

function sanitizeCamera(raw: unknown): CameraSettings {
  const d = DEFAULT_CAMERA_SETTINGS;
  if (!isRecord(raw)) {
    return { ...d };
  }
  const latency = typeof raw.latencyMs === 'number' && Number.isFinite(raw.latencyMs)
    ? Math.max(0, Math.min(LATENCY_MAX_MS, Math.round(raw.latencyMs)))
    : d.latencyMs;
  return {
    facing: pick(raw.facing, ['environment', 'user'], d.facing),
    model: pick(raw.model, ['lite', 'full'], d.model),
    legMode: pick(raw.legMode, ['auto', 'left', 'right'], d.legMode),
    smoothing: pick(raw.smoothing, ['off', 'light', 'medium', 'strong'], d.smoothing),
    latencyMs: latency,
    metricsOn: pick(raw.metricsOn, ['raw', 'smoothed'], d.metricsOn),
    kneesFromEncoder: typeof raw.kneesFromEncoder === 'boolean' ? raw.kneesFromEncoder : d.kneesFromEncoder,
  };
}

function sanitizeDevice(raw: unknown): DeviceSettings {
  if (!isRecord(raw)) {
    return { ...DEFAULT_DEVICE_SETTINGS };
  }
  const candidate = { ...DEFAULT_DEVICE_SETTINGS, ...raw } as DeviceSettings;
  return validateSettings(candidate) === null
    ? {
      rateHz: candidate.rateHz,
      filterNs: candidate.filterNs,
      ratio: candidate.ratio,
      leftDirection: candidate.leftDirection,
      rightDirection: candidate.rightDirection,
      clamp: candidate.clamp,
    }
    : { ...DEFAULT_DEVICE_SETTINGS };
}

const sanitizeLabelText = (value: unknown) => (typeof value === 'string' ? value.slice(0, 24) : '');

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
  const profileId = typeof raw.profileId === 'string' && raw.profileId !== '' ? raw.profileId : null;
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
    profileId,
    subject: profileId !== null && typeof raw.subject === 'string' ? raw.subject.slice(0, 40) : '',
    task: sanitizeLabelText(raw.task),
    device: sanitizeDevice(raw.device),
    camera: sanitizeCamera(raw.camera),
    sitting: raw.sitting === true,
    figure: pick(raw.figure, ['2d', '3d'], DEFAULT_SETTINGS.figure),
    fromFront: raw.fromFront === true,
  };
}
