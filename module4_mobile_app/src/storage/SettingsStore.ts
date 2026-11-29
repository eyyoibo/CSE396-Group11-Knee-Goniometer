/**
 * @file SettingsStore.ts
 * @brief Persists user settings as a small JSON file in the app's documents.
 */

import { File, Paths } from 'expo-file-system';

import { AppSettings, DEFAULT_SETTINGS, sanitizeSettings } from '../settings/settings';

export interface SettingsStore {
  /** Never throws: missing or unreadable settings give the defaults. */
  load(): Promise<AppSettings>;
  save(settings: AppSettings): Promise<void>;
}

const SETTINGS_FILE = 'settings.json';

export class FileSettingsStore implements SettingsStore {
  private fileCache: File | null = null;

  /** Resolved on first use so constructing the store never touches the file system. */
  private get file(): File {
    if (this.fileCache === null) {
      this.fileCache = new File(Paths.document, SETTINGS_FILE);
    }
    return this.fileCache;
  }

  async load(): Promise<AppSettings> {
    try {
      if (!this.file.exists) {
        return { ...DEFAULT_SETTINGS };
      }
      return sanitizeSettings(JSON.parse(await this.file.text()));
    } catch {
      return { ...DEFAULT_SETTINGS };
    }
  }

  async save(settings: AppSettings): Promise<void> {
    if (!this.file.exists) {
      this.file.create();
    }
    await this.file.write(JSON.stringify(settings));
  }
}

export class MemorySettingsStore implements SettingsStore {
  saved: AppSettings;

  constructor(initial: Partial<AppSettings> = {}) {
    this.saved = { ...DEFAULT_SETTINGS, ...initial };
  }

  async load(): Promise<AppSettings> {
    return { ...this.saved };
  }

  async save(settings: AppSettings): Promise<void> {
    this.saved = { ...settings };
  }
}
