/**
 * @file SessionStore.test.ts
 * @brief File and in-memory session stores.
 *
 * expo-file-system is replaced by a small in-memory file system so the real
 * FileSessionStore code (paths, index file, CSV files) runs in the test.
 */

import { SessionSample, SessionSummary } from '../../recording/types';
import { FileSessionStore, MemorySessionStore, SessionStore } from '../SessionStore';

jest.mock('expo-file-system', () => {
  const files = new Map<string, string>();
  const dirs = new Set<string>();
  const join = (parts: unknown[]) => parts
    .map((p) => (typeof p === 'string' ? p : (p as { uri: string }).uri))
    .join('/')
    .replace(/\/+/g, '/')
    .replace('file:/', 'file:///');

  class Directory {
    uri: string;

    constructor(...parts: unknown[]) {
      this.uri = join(parts);
    }

    get exists() {
      return dirs.has(this.uri);
    }

    create() {
      dirs.add(this.uri);
    }
  }

  class File {
    uri: string;

    constructor(...parts: unknown[]) {
      this.uri = join(parts);
    }

    get exists() {
      return files.has(this.uri);
    }

    get size() {
      return files.get(this.uri)?.length ?? 0;
    }

    create() {
      files.set(this.uri, '');
    }

    async write(content: string) {
      files.set(this.uri, content);
    }

    async text() {
      const content = files.get(this.uri);
      if (content === undefined) {
        throw new Error(`ENOENT ${this.uri}`);
      }
      return content;
    }

    delete() {
      files.delete(this.uri);
    }
  }

  return {
    Directory,
    File,
    Paths: { document: new Directory('file:///data/docs') },
    __files: files,
  };
});

// eslint-disable-next-line @typescript-eslint/no-require-imports
const fsMock = require('expo-file-system') as { __files: Map<string, string> };

const summary = (id: string, startedAt: number): SessionSummary => ({
  id,
  fileName: `${id}.csv`,
  startedAt,
  durationMs: 1000,
  sampleCount: 1,
  sourceKind: 'mock',
  deviceName: 'Simulation',
  left: { min: 0, max: 10, mean: 5, rom: 10 },
  right: null,
  lostPackets: 0,
  truncated: false,
});

const SAMPLES: SessionSample[] = [
  { timestampMs: 0, seq: 0, leftCount: 0, rightCount: 0, leftAngle: 0, rightAngle: 0 },
  { timestampMs: 20, seq: 1, leftCount: 556, rightCount: 0, leftAngle: 10.008, rightAngle: 0 },
];

describe.each<[string, () => SessionStore]>([
  ['FileSessionStore', () => new FileSessionStore()],
  ['MemorySessionStore', () => new MemorySessionStore()],
])('%s', (_, create) => {
  beforeEach(() => fsMock.__files.clear());

  it('starts empty', async () => {
    await expect(create().list()).resolves.toEqual([]);
  });

  it('saves, lists newest first and loads samples back', async () => {
    const store = create();
    await store.save(summary('session_a', 1000), SAMPLES);
    await store.save(summary('session_b', 2000), SAMPLES);

    expect((await store.list()).map((s) => s.id)).toEqual(['session_b', 'session_a']);
    await expect(store.loadSamples('session_a')).resolves.toEqual(SAMPLES);
  });

  it('gives a duplicate id a suffix instead of overwriting', async () => {
    const store = create();
    await store.save(summary('session_x', 1000), SAMPLES);
    const second = await store.save(summary('session_x', 1000), SAMPLES);
    expect(second).toMatchObject({ id: 'session_x_2', fileName: 'session_x_2.csv' });
    expect(await store.list()).toHaveLength(2);
  });

  it('reports storage usage and clears everything', async () => {
    const store = create();
    await store.save(summary('session_a', 1000), SAMPLES);
    await store.save(summary('session_b', 2000), SAMPLES);
    const info = await store.storageInfo();
    expect(info.sessionCount).toBe(2);
    expect(info.bytes).toBeGreaterThan(0);

    await store.clear();
    await expect(store.list()).resolves.toEqual([]);
    await expect(store.storageInfo()).resolves.toEqual({ sessionCount: 0, bytes: 0 });
  });

  it('removes a session', async () => {
    const store = create();
    await store.save(summary('session_a', 1000), SAMPLES);
    await store.remove('session_a');
    await expect(store.list()).resolves.toEqual([]);
    await expect(store.loadSamples('session_a')).rejects.toThrow();
  });
});

describe('FileSessionStore files', () => {
  beforeEach(() => fsMock.__files.clear());

  it('writes the CSV and the index into the sessions folder', async () => {
    const store = new FileSessionStore();
    await store.save(summary('session_a', 1000), SAMPLES);
    const uri = store.fileUri('session_a');

    expect(uri).toBe('file:///data/docs/sessions/session_a.csv');
    expect(fsMock.__files.get(uri)).toMatch(/^timestamp_ms,seq,/);
    expect(JSON.parse(fsMock.__files.get('file:///data/docs/sessions/index.json')!)).toHaveLength(1);
  });

  it('treats a corrupt index as empty instead of failing', async () => {
    const store = new FileSessionStore();
    await store.save(summary('session_a', 1000), SAMPLES);
    fsMock.__files.set('file:///data/docs/sessions/index.json', '{not json');
    await expect(store.list()).resolves.toEqual([]);
  });
});
