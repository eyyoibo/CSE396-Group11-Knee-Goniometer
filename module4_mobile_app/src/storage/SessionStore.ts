/**
 * @file SessionStore.ts
 * @brief Saving, listing, loading and deleting recorded sessions.
 *
 * FileSessionStore keeps one CSV file per session plus a small JSON index
 * (the summaries shown in the History list) in the app's document directory.
 * MemorySessionStore implements the same interface for tests.
 */

import { Directory, File, Paths } from 'expo-file-system';

import { SESSIONS_DIR, SESSIONS_INDEX_FILE } from '../config/recording';
import { csvToSamples, samplesToCsv } from '../recording/csv';
import { SessionSample, SessionSummary } from '../recording/types';

export interface SessionStore {
  /** Saved sessions, newest first. */
  list(): Promise<SessionSummary[]>;
  /** Saves a session; returns its summary (the id may get a suffix if taken). */
  save(summary: SessionSummary, samples: readonly SessionSample[]): Promise<SessionSummary>;
  loadSamples(id: string): Promise<SessionSample[]>;
  remove(id: string): Promise<void>;
  /** Location of the CSV file, for the share sheet. */
  fileUri(id: string): string;
  /** Number of saved sessions and the space their CSV files take. */
  storageInfo(): Promise<StorageInfo>;
  /** Deletes every saved session. */
  clear(): Promise<void>;
}

export interface StorageInfo {
  sessionCount: number;
  bytes: number;
}

const newestFirst = (a: SessionSummary, b: SessionSummary) => b.startedAt - a.startedAt;

/** Makes the id unique by appending _2, _3, ... if needed. */
function uniqueSummary(summary: SessionSummary, existing: readonly SessionSummary[]): SessionSummary {
  const taken = new Set(existing.map((s) => s.id));
  let id = summary.id;
  for (let n = 2; taken.has(id); n += 1) {
    id = `${summary.id}_${n}`;
  }
  return { ...summary, id, fileName: `${id}.csv` };
}

export class FileSessionStore implements SessionStore {
  private dirCache: Directory | null = null;

  /** baseDir defaults to the app's document directory (resolved on first use). */
  constructor(private readonly baseDir?: Directory) {}

  private get dir(): Directory {
    if (this.dirCache === null) {
      this.dirCache = new Directory(this.baseDir ?? Paths.document, SESSIONS_DIR);
    }
    return this.dirCache;
  }

  async list(): Promise<SessionSummary[]> {
    return (await this.readIndex()).sort(newestFirst);
  }

  async save(summary: SessionSummary, samples: readonly SessionSample[]): Promise<SessionSummary> {
    this.ensureDir();
    const index = await this.readIndex();
    const saved = uniqueSummary(summary, index);
    const file = new File(this.dir, saved.fileName);
    file.create({ overwrite: true });
    await file.write(samplesToCsv(samples));
    await this.writeIndex([...index, saved]);
    return saved;
  }

  async loadSamples(id: string): Promise<SessionSample[]> {
    return csvToSamples(await new File(this.dir, `${id}.csv`).text());
  }

  async remove(id: string): Promise<void> {
    const file = new File(this.dir, `${id}.csv`);
    if (file.exists) {
      file.delete();
    }
    const index = await this.readIndex();
    await this.writeIndex(index.filter((s) => s.id !== id));
  }

  fileUri(id: string): string {
    return new File(this.dir, `${id}.csv`).uri;
  }

  async storageInfo(): Promise<StorageInfo> {
    const index = await this.readIndex();
    const bytes = index.reduce((sum, s) => {
      const file = new File(this.dir, s.fileName);
      return sum + (file.exists ? file.size ?? 0 : 0);
    }, 0);
    return { sessionCount: index.length, bytes };
  }

  async clear(): Promise<void> {
    const index = await this.readIndex();
    index.forEach((s) => {
      const file = new File(this.dir, s.fileName);
      if (file.exists) {
        file.delete();
      }
    });
    if (this.dir.exists) {
      await this.writeIndex([]);
    }
  }

  private ensureDir(): void {
    if (!this.dir.exists) {
      this.dir.create({ intermediates: true });
    }
  }

  private indexFile(): File {
    return new File(this.dir, SESSIONS_INDEX_FILE);
  }

  private async readIndex(): Promise<SessionSummary[]> {
    const file = this.indexFile();
    if (!this.dir.exists || !file.exists) {
      return [];
    }
    try {
      const parsed: unknown = JSON.parse(await file.text());
      return Array.isArray(parsed) ? (parsed as SessionSummary[]) : [];
    } catch {
      // A corrupt index should not lock the user out of new recordings.
      return [];
    }
  }

  private async writeIndex(index: readonly SessionSummary[]): Promise<void> {
    this.ensureDir();
    const file = this.indexFile();
    if (!file.exists) {
      file.create();
    }
    await file.write(JSON.stringify(index));
  }
}

/** In-memory store with the same behavior, for tests. */
export class MemorySessionStore implements SessionStore {
  private readonly sessions = new Map<string, { summary: SessionSummary; csv: string }>();

  async list(): Promise<SessionSummary[]> {
    return [...this.sessions.values()].map((s) => s.summary).sort(newestFirst);
  }

  async save(summary: SessionSummary, samples: readonly SessionSample[]): Promise<SessionSummary> {
    const saved = uniqueSummary(summary, await this.list());
    this.sessions.set(saved.id, { summary: saved, csv: samplesToCsv(samples) });
    return saved;
  }

  async loadSamples(id: string): Promise<SessionSample[]> {
    const entry = this.sessions.get(id);
    if (entry === undefined) {
      throw new Error(`Session not found: ${id}`);
    }
    return csvToSamples(entry.csv);
  }

  async remove(id: string): Promise<void> {
    this.sessions.delete(id);
  }

  fileUri(id: string): string {
    return `memory://sessions/${id}.csv`;
  }

  async storageInfo(): Promise<StorageInfo> {
    const entries = [...this.sessions.values()];
    return {
      sessionCount: entries.length,
      bytes: entries.reduce((sum, e) => sum + e.csv.length, 0),
    };
  }

  async clear(): Promise<void> {
    this.sessions.clear();
  }

  /** Raw CSV text, for assertions in tests. */
  csv(id: string): string | undefined {
    return this.sessions.get(id)?.csv;
  }
}
