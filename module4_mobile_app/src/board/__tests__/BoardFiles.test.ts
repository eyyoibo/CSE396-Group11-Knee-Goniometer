/**
 * @file BoardFiles.test.ts
 * @brief Fetched sectors and the ledger on a small in-memory file system.
 */

import { FileBoardFiles } from '../BoardFiles';

jest.mock('expo-file-system', () => {
  const files = new Map<string, Uint8Array | string>();
  const dirs = new Set<string>();
  const join = (parts: (string | { uri: string })[]) => parts.map((p) => (typeof p === 'string' ? p : p.uri)).join('/');
  class File {
    uri: string;

    constructor(...parts: (string | { uri: string })[]) { this.uri = join(parts); }

    get exists() { return files.has(this.uri); }

    create() {
      if (!dirs.has(this.uri.slice(0, this.uri.lastIndexOf('/')))) {
        throw new Error('no such folder');
      }
      files.set(this.uri, '');
    }

    async write(content: Uint8Array | string) { files.set(this.uri, content); }

    async bytes() { return files.get(this.uri); }

    async text() { return files.get(this.uri); }

    async move(to: File) {
      files.set(to.uri, files.get(this.uri) ?? '');
      files.delete(this.uri);
    }
  }
  class Directory {
    uri: string;

    constructor(...parts: (string | { uri: string })[]) { this.uri = join(parts); }

    get exists() { return dirs.has(this.uri); }

    create() {
      this.uri.split('/').forEach((_, i, all) => dirs.add(all.slice(0, i + 1).join('/')));
    }

    delete() {
      [...files.keys()].filter((f) => f.startsWith(`${this.uri}/`)).forEach((f) => files.delete(f));
      dirs.delete(this.uri);
    }
  }
  return { File, Directory, Paths: { document: { uri: 'docs' } }, __files: files };
});

// eslint-disable-next-line @typescript-eslint/no-require-imports
const { __files: disk } = require('expo-file-system') as { __files: Map<string, Uint8Array | string> };

const KEY = '3-0000abcd';

it('keeps sectors in order and stops at the first gap or damage', async () => {
  const files = new FileBoardFiles();
  expect(await files.sectors(KEY)).toEqual([]);
  await files.writeSector(KEY, 0, Uint8Array.of(1, 2, 3));
  await files.writeSector(KEY, 1, new Uint8Array(0)); // unreadable on the board
  await files.writeSector(KEY, 2, Uint8Array.of(9));
  await files.writeSector(KEY, 4, Uint8Array.of(7));
  expect((await new FileBoardFiles().sectors(KEY)).map((s) => [...s])).toEqual([[1, 2, 3], [], [9]]);

  const file = disk.get(`docs/board/${KEY}/2.bin`) as Uint8Array;
  file[4] ^= 1;
  expect(await files.sectors(KEY)).toHaveLength(2);
  disk.set(`docs/board/${KEY}/0.bin`, ''); // cut off by a crash while writing
  disk.set(`docs/board/${KEY}/0.bin`, new Uint8Array(0));
  expect(await files.sectors(KEY)).toEqual([]);
  await files.removeSectors(KEY);
  expect([...disk.keys()]).toEqual([]);
});

it('remembers what is saved', async () => {
  const files = new FileBoardFiles();
  expect(await files.ledger()).toEqual({});
  await files.setSaved(KEY, { sessionIds: ['a', 'b'], checksum: 4294967295 });
  expect(await new FileBoardFiles().ledger()).toEqual({ [KEY]: { sessionIds: ['a', 'b'], checksum: 4294967295 } });
  await files.setSaved(KEY, null);
  expect(await files.ledger()).toEqual({});
  expect([...disk.keys()]).toEqual(['docs/board/saved.json']);
});
