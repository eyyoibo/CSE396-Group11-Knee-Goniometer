/**
 * @file settings.test.ts
 * @brief Settings validation, stores and unit formatting.
 */

import { FileSettingsStore, MemorySettingsStore } from '../../storage/SettingsStore';
import { formatAngle, formatBytes } from '../../utils/format';
import { DEFAULT_SETTINGS, sanitizeSettings } from '../settings';

jest.mock('expo-file-system', () => {
  const files = new Map<string, string>();
  class File {
    uri: string;

    constructor(...parts: { uri?: string }[] | string[]) {
      this.uri = parts.map((p) => (typeof p === 'string' ? p : p.uri)).join('/');
    }

    get exists() {
      return files.has(this.uri);
    }

    create() {
      files.set(this.uri, '');
    }

    async write(content: string) {
      files.set(this.uri, content);
    }

    async text() {
      return files.get(this.uri) ?? '';
    }
  }
  return { File, Paths: { document: { uri: 'file:///docs' } }, __files: files };
});

// eslint-disable-next-line @typescript-eslint/no-require-imports
const fsMock = require('expo-file-system') as { __files: Map<string, string> };

describe('sanitizeSettings', () => {
  it('returns the defaults for missing or malformed input', () => {
    expect(sanitizeSettings(undefined)).toEqual(DEFAULT_SETTINGS);
    expect(sanitizeSettings('nope')).toEqual(DEFAULT_SETTINGS);
    expect(sanitizeSettings([1, 2])).toEqual(DEFAULT_SETTINGS);
  });

  it('keeps how the figures are looked at', () => {
    expect(sanitizeSettings({ figure: '2d', fromFront: true })).toEqual({ ...DEFAULT_SETTINGS, figure: '2d', fromFront: true });
    expect(sanitizeSettings({ figure: '4d', fromFront: 'yes' })).toEqual(DEFAULT_SETTINGS);
  });

  it('keeps valid fields and replaces invalid ones', () => {
    expect(sanitizeSettings({
      autoConnect: true,
      angleUnit: 'grad',
      lastSourceKind: 'bluetooth',
      lastDevice: { name: 'ESP32_GONIOMETER', address: 'AA:BB', extra: 1 },
    })).toEqual({
      ...DEFAULT_SETTINGS,
      autoConnect: true,
      angleUnit: 'deg',
      lastSourceKind: 'bluetooth',
      lastDevice: { name: 'ESP32_GONIOMETER', address: 'AA:BB' },
    });
    expect(sanitizeSettings({ lastDevice: { name: 5 } }).lastDevice).toBeNull();
  });
});

describe('FileSettingsStore', () => {
  beforeEach(() => fsMock.__files.clear());

  it('loads the defaults before anything is saved', async () => {
    await expect(new FileSettingsStore().load()).resolves.toEqual(DEFAULT_SETTINGS);
  });

  it('saves and loads settings as JSON', async () => {
    const store = new FileSettingsStore();
    const settings = { ...DEFAULT_SETTINGS, autoConnect: true, angleUnit: 'rad' as const };
    await store.save(settings);
    await expect(new FileSettingsStore().load()).resolves.toEqual(settings);
    expect(fsMock.__files.get('file:///docs/settings.json')).toContain('"angleUnit":"rad"');
  });

  it('falls back to the defaults when the file is corrupt', async () => {
    fsMock.__files.set('file:///docs/settings.json', '{oops');
    await expect(new FileSettingsStore().load()).resolves.toEqual(DEFAULT_SETTINGS);
  });
});

describe('MemorySettingsStore', () => {
  it('starts from the defaults plus overrides and remembers saves', async () => {
    const store = new MemorySettingsStore({ autoConnect: true });
    expect((await store.load()).autoConnect).toBe(true);
    await store.save({ ...DEFAULT_SETTINGS, angleUnit: 'rad' });
    expect(store.saved.angleUnit).toBe('rad');
  });
});

describe('formatAngle / formatBytes', () => {
  it('formats degrees and radians', () => {
    expect(formatAngle(45.27, 'deg')).toBe('45.3°');
    expect(formatAngle(90, 'rad')).toBe('1.571 rad');
    expect(formatAngle(Number.NaN, 'rad')).toBe('--');
    expect(formatAngle(Number.NaN, 'deg', '--.-°')).toBe('--.-°');
  });

  it('formats byte counts', () => {
    expect(formatBytes(512)).toBe('512 B');
    expect(formatBytes(2048)).toBe('2.0 KB');
    expect(formatBytes(5 * 1024 * 1024 + 1)).toBe('5.0 MB');
  });
});
