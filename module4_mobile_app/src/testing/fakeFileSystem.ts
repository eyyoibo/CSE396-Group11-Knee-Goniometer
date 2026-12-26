/**
 * @file fakeFileSystem.ts
 * @brief expo-file-system in memory, for the tests of the stores.
 *
 * Use: jest.mock('expo-file-system', () => jest.requireActual('../../testing/fakeFileSystem').fakeFileSystem());
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

/** Path of a file -> its bytes. */
export type Disk = Map<string, Uint8Array>;

export function fakeFileSystem() {
  const disk: Disk = new Map();
  const folders = new Set<string>();
  const join = (parts: (string | { uri: string })[]) => parts
    .map((p) => (typeof p === 'string' ? p : p.uri)).join('/');
  const nameOf = (uri: string) => uri.slice(uri.lastIndexOf('/') + 1);

  class File {
    uri: string;

    constructor(...parts: (string | { uri: string })[]) {
      this.uri = join(parts);
    }

    get name() {
      return nameOf(this.uri);
    }

    get exists() {
      return disk.has(this.uri);
    }

    get size() {
      return disk.get(this.uri)?.length ?? 0;
    }

    create({ overwrite = false } = {}) {
      if (disk.has(this.uri) && !overwrite) {
        throw new Error(`exists: ${this.uri}`);
      }
      if (!folders.has(this.uri.slice(0, this.uri.lastIndexOf('/')))) {
        throw new Error(`no folder: ${this.uri}`);
      }
      disk.set(this.uri, new Uint8Array(0));
    }

    async write(content: string | Uint8Array) {
      disk.set(this.uri, typeof content === 'string' ? new TextEncoder().encode(content) : content.slice());
    }

    async bytes() {
      const content = disk.get(this.uri);
      if (content === undefined) {
        throw new Error(`missing: ${this.uri}`);
      }
      return content;
    }

    async text() {
      return new TextDecoder().decode(await this.bytes());
    }

    async move(target: File, { overwrite = false } = {}) {
      if (disk.has(target.uri) && !overwrite) {
        throw new Error(`exists: ${target.uri}`);
      }
      disk.set(target.uri, await this.bytes());
      disk.delete(this.uri);
      this.uri = target.uri;
    }

    delete() {
      if (!disk.delete(this.uri)) {
        throw new Error(`missing: ${this.uri}`);
      }
    }
  }

  class Directory {
    uri: string;

    constructor(...parts: (string | { uri: string })[]) {
      this.uri = join(parts);
    }

    get name() {
      return nameOf(this.uri);
    }

    get exists() {
      return folders.has(this.uri);
    }

    create() {
      this.uri.split('/').forEach((_, i, parts) => folders.add(parts.slice(0, i + 1).join('/')));
    }

    list() {
      const inside = (uri: string) => uri.startsWith(`${this.uri}/`) && !uri.slice(this.uri.length + 1).includes('/');
      return [
        ...[...disk.keys()].filter(inside).map((uri) => new File(uri)),
        ...[...folders].filter(inside).map((uri) => new Directory(uri)),
      ];
    }

    delete() {
      const inside = (uri: string) => uri === this.uri || uri.startsWith(`${this.uri}/`);
      [...disk.keys()].filter(inside).forEach((uri) => disk.delete(uri));
      [...folders].filter(inside).forEach((uri) => folders.delete(uri));
    }
  }

  const Paths = { document: new Directory('file:///Doğan app/files'), cache: new Directory('file:///Doğan app/cache') };
  Paths.document.create();
  Paths.cache.create();
  return { File, Directory, Paths, disk };
}
