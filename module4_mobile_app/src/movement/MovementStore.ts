/**
 * @file MovementStore.ts
 * @brief The movement library: one .kgmove file per movement, as in the desktop
 *        program (module2_desktop/src/movement/movement_store.cpp).
 *
 * The files hold the course of the joints and the texts, nothing about the person
 * who was recorded. The calculated example is always first and has no file.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Directory, File, Paths } from 'expo-file-system';

import { Info, MOVEMENT_FILE_CAPACITY, Status } from '../../modules/knee-goniometer';
import { exampleMovement, Movement, movementFromFile } from './movement';

export const EXTENSION = '.kgmove';
const FOLDER = 'movements';

export interface MovementList {
  /** The example first, then sorted by name. */
  movements: Movement[];
  /** Files that were left out, as sentences for the user. */
  problems: string[];
}

export const EXAMPLE_ID = exampleMovement().id;

/** Names that look the same are the same. */
const comparable = (name: string) => (
  name.normalize('NFKC').replace(/\s+/g, ' ').trim().toUpperCase().toLowerCase()
);

export const isNameFree = (movements: readonly Movement[], name: string, exceptId = ''): boolean => (
  !movements.some((m) => m.id !== exceptId && comparable(m.name) === comparable(name))
);

/** Why these texts cannot be used; null = they can. */
export function textProblem(status: number, name: string): string | null {
  if (status === Status.ok) {
    return null;
  }
  if (status !== Status.size) {
    return 'The text has characters that cannot be saved.';
  }
  return name.trim() === '' ? 'Enter a name.' : 'The text is too long.';
}

/** The rules; where the files lie is left to the two classes below. */
export abstract class MovementStore {
  /** Name without the ending, and contents; null = it cannot be read. */
  protected abstract files(): Promise<[name: string, contents: Uint8Array | null][]>;
  protected abstract write(id: string, contents: Uint8Array): Promise<void>;
  protected abstract erase(id: string): Promise<void>;

  async list(): Promise<MovementList> {
    const movements: Movement[] = [];
    const problems: string[] = [];
    for (const [name, contents] of await this.files()) {
      const movement = contents === null ? null : movementFromFile(contents);
      if (movement === null) {
        problems.push(`${name}${EXTENSION} was left out: ${contents === null ? 'it cannot be read.' : 'the file is damaged.'}`);
      } else if (movement.id !== name || movement.id === EXAMPLE_ID) {
        problems.push(`${name}${EXTENSION} was left out: the file was renamed.`);
      } else {
        movements.push(movement);
      }
    }
    movements.sort((a, b) => a.name.localeCompare(b.name));
    return { movements: [exampleMovement(), ...movements], problems };
  }

  /** Adds a recorded or a received movement. Throws with the reason. */
  async create(movement: Movement): Promise<void> {
    const { movements } = await this.list();
    if (movements.some((m) => m.id === movement.id)) {
      throw new Error('This movement was already saved.');
    }
    await this.save(movement, movements);
  }

  /** Throws with the reason. */
  async setText(id: string, name: string, description: string): Promise<void> {
    const { movements } = await this.list();
    const old = movements.find((m) => m.id === id);
    if (old === undefined) {
      throw new Error('This movement does not exist any more.');
    }
    if (id === EXAMPLE_ID) {
      throw new Error('The example cannot be changed.');
    }
    const { movement, status } = old.withText(name, description);
    if (movement === null) {
      throw new Error(textProblem(status, name) ?? '');
    }
    await this.save(movement.withVersion(old.info[Info.version] + 1), movements);
  }

  async remove(id: string): Promise<void> {
    if (id === EXAMPLE_ID) {
      throw new Error('The example cannot be deleted.');
    }
    if (!(await this.list()).movements.some((m) => m.id === id)) {
      throw new Error('This movement does not exist any more.');
    }
    await this.erase(id);
  }

  private async save(movement: Movement, others: readonly Movement[]): Promise<void> {
    if (!isNameFree(others, movement.name, movement.id)) {
      throw new Error('There is already a movement with this name.');
    }
    const contents = movement.toFile();
    if (contents === null) {
      throw new Error('This movement cannot be saved: a value is outside its limits.');
    }
    await this.write(movement.id, contents);
  }
}

export class FileMovementStore extends MovementStore {
  /** Resolved on first use, so constructing the store never touches the file system. */
  private folder(): Directory {
    return new Directory(Paths.document, FOLDER);
  }

  protected async files(): Promise<[string, Uint8Array | null][]> {
    const folder = this.folder();
    if (!folder.exists) {
      return [];
    }
    const found: [string, Uint8Array | null][] = [];
    for (const entry of folder.list()) {
      if (entry instanceof File && entry.name.endsWith(EXTENSION)) {
        // A file that is too long is not ours: it is not read, but reported as damaged.
        const contents = entry.size > MOVEMENT_FILE_CAPACITY
          ? new Uint8Array(0) : await entry.bytes().catch(() => null);
        found.push([entry.name.slice(0, -EXTENSION.length), contents]);
      }
    }
    return found.sort(([a], [b]) => (a < b ? -1 : 1));
  }

  protected async write(id: string, contents: Uint8Array): Promise<void> {
    const folder = this.folder();
    if (!folder.exists) {
      folder.create({ intermediates: true });
    }
    // An interrupted write must not damage the old file.
    const next = new File(folder, `${id}.tmp`);
    next.create({ overwrite: true });
    await next.write(contents);
    await next.move(new File(folder, `${id}${EXTENSION}`), { overwrite: true });
  }

  protected async erase(id: string): Promise<void> {
    new File(this.folder(), `${id}${EXTENSION}`).delete();
  }
}

/** The same in memory, for the web version and the tests. */
export class MemoryMovementStore extends MovementStore {
  readonly disk = new Map<string, Uint8Array>();

  protected async files(): Promise<[string, Uint8Array | null][]> {
    return [...this.disk];
  }

  protected async write(id: string, contents: Uint8Array): Promise<void> {
    this.disk.set(id, contents);
  }

  protected async erase(id: string): Promise<void> {
    this.disk.delete(id);
  }
}

/** Name of the file somebody else gets: the name of the movement, without what a file name must not have. */
export function sharedFileName(movement: Movement): string {
  const name = movement.name.replace(/[\u0000-\u001f\\/:*?"<>|]+/g, ' ').replace(/\s+/g, ' ').trim().replace(/^\.+|\.+$/g, '');
  return `${Array.from(name).slice(0, 60).join('') || 'movement'}${EXTENSION}`;
}
