/**
 * @file SessionStore.ts
 * @brief Saving, listing, loading and deleting recorded sessions.
 *
 * FileSessionStore keeps one CSV file per session, a JSON file with the person,
 * the task and the results beside it (as the desktop does), and a small index
 * (the summaries shown in the History list) in the app's document directory.
 * MemorySessionStore implements the same interface for tests.
 *
 * Robustness of the file store:
 *  - Operations run one at a time, so concurrent saves/deletes cannot drop
 *    each other's index entries.
 *  - The index is written to a temporary file and then moved into place, so
 *    an interrupted write never leaves a half-written index.
 *  - Index entries are validated on every read; CSV paths are derived from
 *    validated ids only.
 *  - A damaged index is kept as index.corrupt.json and rebuilt from the CSV
 *    files; CSV files missing from the index (e.g. after a crash) are added back.
 *  - clear() removes the whole sessions folder, including any stray files.
 */

import { Directory, File, Paths } from 'expo-file-system';

import { SESSIONS_DIR, SESSIONS_INDEX_FILE } from '../config/recording';
import { csvToSamples, samplesToCsv } from '../recording/csv';
import { metadataJson, readMetadata, SessionDetails } from '../recording/metadata';
import { SessionSample, SessionSummary } from '../recording/types';
import {
  idFromFileName,
  isValidSessionId,
  metadataFileName,
  sanitizeSummary,
  sessionFileName,
  summaryFromSamples,
} from './sessionIndex';

export interface SessionStore {
  /** Saved sessions, newest first. */
  list(): Promise<SessionSummary[]>;
  /** Saves a session; returns its summary (the id may get a suffix if taken). */
  save(summary: SessionSummary, samples: readonly SessionSample[], details?: SessionDetails): Promise<SessionSummary>;
  loadSamples(id: string): Promise<SessionSample[]>;
  /** The text of the CSV file. */
  loadCsv(id: string): Promise<string>;
  remove(id: string): Promise<void>;
  /** Number of saved sessions and the space their CSV files take. */
  storageInfo(): Promise<StorageInfo>;
  /** Deletes every saved session. */
  clear(): Promise<void>;
}

export interface StorageInfo {
  sessionCount: number;
  bytes: number;
}

/** Temporary file the index is written to before it replaces index.json. */
export const SESSIONS_INDEX_TMP_FILE = `${SESSIONS_INDEX_FILE}.tmp`;

/** Where a damaged index is kept for inspection. */
export const SESSIONS_INDEX_CORRUPT_FILE = 'index.corrupt.json';

const newestFirst = (a: SessionSummary, b: SessionSummary) => b.startedAt - a.startedAt;

/** Throws for ids that are not session ids (e.g. containing path separators). */
function assertValidId(id: string): void {
  if (!isValidSessionId(id)) {
    throw new Error(`Invalid session id: ${id}`);
  }
}

/** Makes the id unique by appending _2, _3, ... if needed. */
function uniqueSummary(summary: SessionSummary, existing: readonly SessionSummary[]): SessionSummary {
  const taken = new Set(existing.map((s) => s.id));
  let { id } = summary;
  for (let n = 2; taken.has(id); n += 1) {
    id = `${summary.id}_${n}`;
  }
  return { ...summary, id, fileName: sessionFileName(id) };
}

interface IndexRead {
  entries: SessionSummary[];
  /** The index file exists but is not a JSON array. */
  corrupt: boolean;
}

export class FileSessionStore implements SessionStore {
  private dirCache: Directory | null = null;

  /** Tail of the operation queue; every public operation waits for the previous one. */
  private queue: Promise<unknown> = Promise.resolve();

  /** Orphaned CSV files have been looked for (once per store instance). */
  private reconciled = false;

  /** baseDir defaults to the app's document directory (resolved on first use). */
  constructor(private readonly baseDir?: Directory) {}

  private get dir(): Directory {
    if (this.dirCache === null) {
      this.dirCache = new Directory(this.baseDir ?? Paths.document, SESSIONS_DIR);
    }
    return this.dirCache;
  }

  list(): Promise<SessionSummary[]> {
    return this.run(async () => (await this.loadIndex()).sort(newestFirst));
  }

  save(summary: SessionSummary, samples: readonly SessionSample[], details?: SessionDetails): Promise<SessionSummary> {
    return this.run(async () => {
      this.ensureDir();
      const index = await this.loadIndex();
      const saved = uniqueSummary(summary, index);
      const file = new File(this.dir, saved.fileName);
      file.create({ overwrite: true });
      await file.write(samplesToCsv(samples));
      const metadata = new File(this.dir, metadataFileName(saved.id));
      metadata.create({ overwrite: true });
      await metadata.write(metadataJson(saved, samples, details));
      await this.writeIndex([...index, saved]);
      return saved;
    });
  }

  async loadSamples(id: string): Promise<SessionSample[]> {
    return csvToSamples(await this.loadCsv(id));
  }

  loadCsv(id: string): Promise<string> {
    return this.run(async () => {
      assertValidId(id);
      return new File(this.dir, sessionFileName(id)).text();
    });
  }

  remove(id: string): Promise<void> {
    return this.run(async () => {
      assertValidId(id);
      // The recording first: without it the JSON file is not listed any more.
      [sessionFileName(id), metadataFileName(id)].forEach((name) => {
        const file = new File(this.dir, name);
        if (file.exists) {
          file.delete();
        }
      });
      const index = await this.loadIndex();
      if (index.some((s) => s.id === id)) {
        await this.writeIndex(index.filter((s) => s.id !== id));
      }
    });
  }

  storageInfo(): Promise<StorageInfo> {
    return this.run(async () => {
      const index = await this.loadIndex();
      const bytes = index.reduce((sum, s) => {
        const file = new File(this.dir, sessionFileName(s.id));
        return sum + (file.exists ? file.size ?? 0 : 0);
      }, 0);
      return { sessionCount: index.length, bytes };
    });
  }

  clear(): Promise<void> {
    return this.run(async () => {
      // Removing the folder also removes files the index does not know about.
      if (this.dir.exists) {
        this.dir.delete();
      }
      this.reconciled = true;
    });
  }

  /** Queues `task` after every earlier operation, whether that one succeeded or not. */
  private run<T>(task: () => Promise<T>): Promise<T> {
    const result = this.queue.then(task, task);
    this.queue = result.catch(() => undefined);
    return result;
  }

  private ensureDir(): void {
    if (!this.dir.exists) {
      this.dir.create({ intermediates: true });
    }
  }

  private indexFile(): File {
    return new File(this.dir, SESSIONS_INDEX_FILE);
  }

  /**
   * The validated index. On the first read (and whenever the index is damaged)
   * CSV files missing from it are recovered and the repaired index is saved.
   */
  private async loadIndex(): Promise<SessionSummary[]> {
    if (!this.dir.exists) {
      return [];
    }
    const { entries, corrupt } = await this.readIndexFile();
    if (this.reconciled && !corrupt) {
      return entries;
    }
    if (corrupt) {
      await this.indexFile().move(new File(this.dir, SESSIONS_INDEX_CORRUPT_FILE), { overwrite: true });
    }
    const recovered = await this.recoverOrphans(entries);
    this.reconciled = true;
    const repaired = [...entries, ...recovered];
    if (corrupt || recovered.length > 0) {
      await this.writeIndex(repaired);
    }
    return repaired;
  }

  private async readIndexFile(): Promise<IndexRead> {
    const file = this.indexFile();
    if (!file.exists) {
      return { entries: [], corrupt: false };
    }
    let parsed: unknown;
    try {
      parsed = JSON.parse(await file.text());
    } catch {
      return { entries: [], corrupt: true };
    }
    if (!Array.isArray(parsed)) {
      return { entries: [], corrupt: true };
    }
    // Invalid or duplicate entries are dropped; their CSV files are recovered as orphans.
    const seen = new Set<string>();
    const entries: SessionSummary[] = [];
    parsed.forEach((raw) => {
      const summary = sanitizeSummary(raw);
      if (summary !== null && !seen.has(summary.id)) {
        seen.add(summary.id);
        entries.push(summary);
      }
    });
    return { entries, corrupt: false };
  }

  /** Summaries for session CSV files that the index does not list. */
  private async recoverOrphans(known: readonly SessionSummary[]): Promise<SessionSummary[]> {
    const knownIds = new Set(known.map((s) => s.id));
    const recovered: SessionSummary[] = [];
    for (const item of this.dir.list()) {
      if (item instanceof File) {
        const id = idFromFileName(item.name);
        if (id !== null && !knownIds.has(id)) {
          try {
            const summary = summaryFromSamples(id, csvToSamples(await item.text()));
            const metadata = new File(this.dir, metadataFileName(id));
            recovered.push(metadata.exists ? { ...summary, ...readMetadata(await metadata.text()) } : summary);
          } catch {
            // Not a readable session CSV: leave it out of the list.
          }
        }
      }
    }
    return recovered;
  }

  /** Writes the index atomically: temporary file first, then moved over index.json. */
  private async writeIndex(index: readonly SessionSummary[]): Promise<void> {
    this.ensureDir();
    const tmp = new File(this.dir, SESSIONS_INDEX_TMP_FILE);
    tmp.create({ overwrite: true });
    await tmp.write(JSON.stringify(index));
    await tmp.move(this.indexFile(), { overwrite: true });
  }
}

/** In-memory store with the same behavior, for tests. */
export class MemorySessionStore implements SessionStore {
  private readonly sessions = new Map<string, { summary: SessionSummary; csv: string; metadata: string }>();

  async list(): Promise<SessionSummary[]> {
    return [...this.sessions.values()].map((s) => s.summary).sort(newestFirst);
  }

  async save(summary: SessionSummary, samples: readonly SessionSample[], details?: SessionDetails): Promise<SessionSummary> {
    const saved = uniqueSummary(summary, await this.list());
    this.sessions.set(saved.id, {
      summary: saved, csv: samplesToCsv(samples), metadata: metadataJson(saved, samples, details),
    });
    return saved;
  }

  async loadSamples(id: string): Promise<SessionSample[]> {
    return csvToSamples(await this.loadCsv(id));
  }

  async loadCsv(id: string): Promise<string> {
    assertValidId(id);
    const entry = this.sessions.get(id);
    if (entry === undefined) {
      throw new Error(`Session not found: ${id}`);
    }
    return entry.csv;
  }

  async remove(id: string): Promise<void> {
    assertValidId(id);
    this.sessions.delete(id);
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

  /** Raw JSON text beside the CSV file, for assertions in tests. */
  metadata(id: string): string | undefined {
    return this.sessions.get(id)?.metadata;
  }
}
