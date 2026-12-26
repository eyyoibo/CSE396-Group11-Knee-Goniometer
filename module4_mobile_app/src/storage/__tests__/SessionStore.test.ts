/**
 * @file SessionStore.test.ts
 * @brief File and in-memory session stores.
 *
 * expo-file-system is replaced by a small in-memory file system so the real
 * FileSessionStore code (paths, index file, CSV files, moves, folder delete)
 * runs in the test.
 */

import { SessionSample, SessionSummary } from '../../recording/types';
import {
  FileSessionStore,
  MemorySessionStore,
  SESSIONS_INDEX_CORRUPT_FILE,
  SESSIONS_INDEX_TMP_FILE,
  SessionStore,
} from '../SessionStore';

jest.mock('expo-file-system', () => {
  const files = new Map<string, string>();
  const dirs = new Set<string>();
  const join = (parts: unknown[]) => parts
    .map((p) => (typeof p === 'string' ? p : (p as { uri: string }).uri))
    .join('/')
    .replace(/\/+/g, '/')
    .replace('file:/', 'file:///');
  const baseName = (uri: string) => uri.slice(uri.lastIndexOf('/') + 1);

  class File {
    uri: string;

    constructor(...parts: unknown[]) {
      this.uri = join(parts);
    }

    get name() {
      return baseName(this.uri);
    }

    get exists() {
      return files.has(this.uri);
    }

    get size() {
      return files.get(this.uri)?.length ?? 0;
    }

    create(options: { overwrite?: boolean } = {}) {
      if (files.has(this.uri) && !options.overwrite) {
        throw new Error(`EEXIST ${this.uri}`);
      }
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

    async move(destination: File, options: { overwrite?: boolean } = {}) {
      if (files.has(destination.uri) && !options.overwrite) {
        throw new Error(`EEXIST ${destination.uri}`);
      }
      files.set(destination.uri, await this.text());
      files.delete(this.uri);
      this.uri = destination.uri;
    }

    delete() {
      files.delete(this.uri);
    }
  }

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

    /** Direct children only (files; this store never creates subfolders). */
    list() {
      const prefix = `${this.uri}/`;
      return [...files.keys()]
        .filter((uri) => uri.startsWith(prefix) && !uri.slice(prefix.length).includes('/'))
        .map((uri) => new File(uri));
    }

    delete() {
      const prefix = `${this.uri}/`;
      [...files.keys()].filter((uri) => uri.startsWith(prefix)).forEach((uri) => files.delete(uri));
      dirs.delete(this.uri);
    }
  }

  return {
    Directory,
    File,
    Paths: { document: new Directory('file:///data/docs') },
    __files: files,
    __dirs: dirs,
  };
});

// eslint-disable-next-line @typescript-eslint/no-require-imports
const fsMock = require('expo-file-system') as { __files: Map<string, string>; __dirs: Set<string> };

const DIR = 'file:///data/docs/sessions';
const INDEX = `${DIR}/index.json`;
const ID_A = 'session_20261130_101500';
const ID_B = 'session_20261130_113000';

const summary = (id: string, startedAt: number): SessionSummary => ({
  id,
  fileName: `${id}.csv`,
  startedAt,
  durationMs: 1000,
  sampleCount: 2,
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

const CSV = 'timestamp_ms,seq,left_count,right_count,left_angle,right_angle\n'
  + '1000,10,0,0,0.000,5.000\n'
  + '1040,12,1000,0,18.000,7.000\n';

const indexIds = () => (JSON.parse(fsMock.__files.get(INDEX)!) as SessionSummary[]).map((s) => s.id);

function resetFs() {
  fsMock.__files.clear();
  fsMock.__dirs.clear();
}

describe.each<[string, () => SessionStore]>([
  ['FileSessionStore', () => new FileSessionStore()],
  ['MemorySessionStore', () => new MemorySessionStore()],
])('%s', (_, create) => {
  beforeEach(resetFs);

  it('starts empty', async () => {
    await expect(create().list()).resolves.toEqual([]);
  });

  it('saves, lists newest first and loads samples back', async () => {
    const store = create();
    await store.save(summary(ID_A, 1000), SAMPLES);
    await store.save(summary(ID_B, 2000), SAMPLES);

    expect((await store.list()).map((s) => s.id)).toEqual([ID_B, ID_A]);
    await expect(store.loadSamples(ID_A)).resolves.toEqual(SAMPLES);
  });

  it('gives a duplicate id a suffix instead of overwriting', async () => {
    const store = create();
    await store.save(summary(ID_A, 1000), SAMPLES);
    const second = await store.save(summary(ID_A, 1000), SAMPLES);
    expect(second).toMatchObject({ id: `${ID_A}_2`, fileName: `${ID_A}_2.csv` });
    expect(await store.list()).toHaveLength(2);
  });

  it('reports storage usage and clears everything', async () => {
    const store = create();
    await store.save(summary(ID_A, 1000), SAMPLES);
    await store.save(summary(ID_B, 2000), SAMPLES);
    const info = await store.storageInfo();
    expect(info.sessionCount).toBe(2);
    expect(info.bytes).toBeGreaterThan(0);

    await store.clear();
    await expect(store.list()).resolves.toEqual([]);
    await expect(store.storageInfo()).resolves.toEqual({ sessionCount: 0, bytes: 0 });
  });

  it('removes a session', async () => {
    const store = create();
    await store.save(summary(ID_A, 1000), SAMPLES);
    await store.remove(ID_A);
    await expect(store.list()).resolves.toEqual([]);
    await expect(store.loadSamples(ID_A)).rejects.toThrow();
  });

  it('rejects ids that are not session ids', async () => {
    const store = create();
    await expect(store.loadSamples('../settings')).rejects.toThrow('Invalid session id');
    await expect(store.remove('../settings')).rejects.toThrow('Invalid session id');
    await expect(store.loadCsv('session_1/../../x')).rejects.toThrow('Invalid session id');
  });
});

describe('FileSessionStore files', () => {
  beforeEach(resetFs);

  it('writes the CSV and the index into the sessions folder', async () => {
    const store = new FileSessionStore();
    await store.save(summary(ID_A, 1000), SAMPLES);
    expect(fsMock.__files.get(`${DIR}/${ID_A}.csv`)).toMatch(/^timestamp_ms,seq,/);
    expect(await store.loadCsv(ID_A)).toBe(fsMock.__files.get(`${DIR}/${ID_A}.csv`));
    expect(indexIds()).toEqual([ID_A]);
  });

  it('writes person, task and results beside the CSV and deletes them with it', async () => {
    const store = new FileSessionStore();
    await store.save({ ...summary(ID_A, 1000), subject: 'KG-01', profileId: 'b7c1', task: 'SQUAT' }, SAMPLES);
    const path = `${DIR}/${ID_A}.json`;
    expect(JSON.parse(fsMock.__files.get(path)!)).toMatchObject({ profile: { id: 'b7c1', code: 'KG-01' }, summary: { rows: 2 } });

    // A lost index does not lose the person.
    fsMock.__files.delete(INDEX);
    const again = new FileSessionStore();
    expect((await again.list())[0]).toMatchObject({ subject: 'KG-01', profileId: 'b7c1', task: 'SQUAT' });
    await again.remove(ID_A);
    expect(fsMock.__files.has(path)).toBe(false);
  });

  it('leaves no temporary index file behind', async () => {
    const store = new FileSessionStore();
    await store.save(summary(ID_A, 1000), SAMPLES);
    await store.remove(ID_A);
    expect(fsMock.__files.has(`${DIR}/${SESSIONS_INDEX_TMP_FILE}`)).toBe(false);
  });

  it('rebuilds a corrupt index from the CSV files and keeps the damaged copy', async () => {
    await new FileSessionStore().save(summary(ID_A, 1000), SAMPLES);
    fsMock.__files.set(INDEX, '{not json');

    // A new store instance, as after an app restart.
    const store = new FileSessionStore();
    const list = await store.list();

    expect(list.map((s) => s.id)).toEqual([ID_A]);
    expect(list[0]).toMatchObject({ deviceName: 'Recovered', sampleCount: 2 });
    expect(fsMock.__files.get(`${DIR}/${SESSIONS_INDEX_CORRUPT_FILE}`)).toBe('{not json');
    expect(indexIds()).toEqual([ID_A]);

    // A new recording no longer wipes the recovered session from the list.
    await store.save(summary(ID_B, 2000), SAMPLES);
    expect((await store.list()).map((s) => s.id).sort()).toEqual([ID_A, ID_B]);
  });

  it('treats an index that is not an array as corrupt', async () => {
    fsMock.__dirs.add(DIR);
    fsMock.__files.set(`${DIR}/${ID_A}.csv`, CSV);
    fsMock.__files.set(INDEX, '{"sessions": []}');
    expect((await new FileSessionStore().list()).map((s) => s.id)).toEqual([ID_A]);
  });

  it('adds CSV files missing from the index (e.g. after a crash)', async () => {
    fsMock.__dirs.add(DIR);
    fsMock.__files.set(INDEX, JSON.stringify([summary(ID_B, 2000)]));
    fsMock.__files.set(`${DIR}/${ID_A}.csv`, CSV);
    fsMock.__files.set(`${DIR}/notes.txt`, 'not a session');
    fsMock.__files.set(`${DIR}/session_bad.csv`, CSV);

    const list = await new FileSessionStore().list();
    expect(list.map((s) => s.id).sort()).toEqual([ID_A, ID_B]);
    const recovered = list.find((s) => s.id === ID_A)!;
    // Timestamps 1000 -> 1040, one packet missing between seq 10 and 12.
    expect(recovered).toMatchObject({ durationMs: 40, sampleCount: 2, lostPackets: 1 });
    expect(recovered.left).toMatchObject({ min: 0, max: 18 });
    expect(indexIds().sort()).toEqual([ID_A, ID_B]);
  });

  it('skips an unreadable orphan CSV', async () => {
    fsMock.__dirs.add(DIR);
    fsMock.__files.set(`${DIR}/${ID_A}.csv`, 'garbage');
    await expect(new FileSessionStore().list()).resolves.toEqual([]);
  });

  it('drops invalid index entries and never follows their file names', async () => {
    fsMock.__dirs.add(DIR);
    const settings = 'file:///data/docs/settings.json';
    fsMock.__files.set(settings, '{"autoConnect":true}');
    fsMock.__files.set(INDEX, JSON.stringify([
      { ...summary(ID_A, 1000), fileName: '../settings.json' },
      { ...summary('../settings', 1000) },
      { ...summary(ID_B, 2000), durationMs: 'long' },
      'not an object',
    ]));
    fsMock.__files.set(`${DIR}/${ID_A}.csv`, CSV);

    const store = new FileSessionStore();
    const list = await store.list();
    expect(list.map((s) => s.id)).toEqual([ID_A]);
    expect(list[0].fileName).toBe(`${ID_A}.csv`);

    await store.clear();
    expect(fsMock.__files.get(settings)).toBe('{"autoConnect":true}');
  });

  it('clear() also removes files the index does not list', async () => {
    const store = new FileSessionStore();
    await store.save(summary(ID_A, 1000), SAMPLES);
    fsMock.__files.set(`${DIR}/stray.tmp`, 'x');
    fsMock.__files.set(`${DIR}/${SESSIONS_INDEX_CORRUPT_FILE}`, '{old');

    await store.clear();
    expect([...fsMock.__files.keys()].filter((uri) => uri.startsWith(DIR))).toEqual([]);

    // The folder is recreated by the next recording.
    await store.save(summary(ID_B, 2000), SAMPLES);
    expect((await store.list()).map((s) => s.id)).toEqual([ID_B]);
  });

  it('keeps both sessions when two saves run at the same time', async () => {
    const store = new FileSessionStore();
    await Promise.all([
      store.save(summary(ID_A, 1000), SAMPLES),
      store.save(summary(ID_B, 2000), SAMPLES),
    ]);
    expect(indexIds().sort()).toEqual([ID_A, ID_B]);
  });

  it('keeps working after a failed operation', async () => {
    const store = new FileSessionStore();
    await expect(store.loadSamples(ID_A)).rejects.toThrow();
    await store.save(summary(ID_A, 1000), SAMPLES);
    await expect(store.loadSamples(ID_A)).resolves.toEqual(SAMPLES);
  });
});
