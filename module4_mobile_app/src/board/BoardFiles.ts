/**
 * @file BoardFiles.ts
 * @brief What the phone has fetched from the board, until the board has deleted it.
 *
 * Every sector is a file of its own (CRC-32, then the bytes), written before the
 * next one counts as fetched, so a transfer goes on after a lost connection or a
 * closed app. The ledger remembers recordings that are already saved as sessions,
 * so none is saved twice and its checksum is known when the board deletes it.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Directory, File, Paths } from 'expo-file-system';

import { libkg } from '../../modules/knee-goniometer';
import { BoardRecording } from './BoardLog';

const FOLDER = 'board';
const LEDGER_FILE = 'saved.json';

/** Names a recording; contains no personal data. */
export const recordingKey = (r: Pick<BoardRecording, 'id' | 'nonce'>) => `${r.id}-${r.nonce.toString(16).padStart(8, '0')}`;

/** A recording that is saved as sessions of the app. */
export interface SavedRecording {
  sessionIds: string[];
  /** Over all sectors, as the board computes it. */
  checksum: number;
}

export type Ledger = Record<string, SavedRecording>;

export interface BoardFiles {
  /** Sectors from 0 to the first one that is missing or damaged; empty = unreadable on the board. */
  sectors(key: string): Promise<Uint8Array[]>;
  writeSector(key: string, index: number, image: Uint8Array): Promise<void>;
  removeSectors(key: string): Promise<void>;
  ledger(): Promise<Ledger>;
  /** null removes the entry. */
  setSaved(key: string, saved: SavedRecording | null): Promise<void>;
}

export const crcOf = (image: Uint8Array) => (image.length > 0 ? libkg.logCrc(image, image.length) : 0);

function pack(image: Uint8Array): Uint8Array {
  const bytes = new Uint8Array(4 + image.length);
  new DataView(bytes.buffer).setUint32(0, crcOf(image), true);
  bytes.set(image, 4);
  return bytes;
}

/** The sector of a file, or null if the file is damaged. */
function unpack(bytes: Uint8Array): Uint8Array | null {
  if (bytes.length < 4) {
    return null;
  }
  const image = bytes.slice(4);
  return new DataView(bytes.buffer, bytes.byteOffset).getUint32(0, true) === crcOf(image) ? image : null;
}

/** Accepts only well-formed entries: the file could be damaged. */
export function parseLedger(text: string): Ledger {
  const out: Ledger = {};
  try {
    Object.entries(JSON.parse(text) as Record<string, SavedRecording>).forEach(([key, value]) => {
      if (/^\d+-[0-9a-f]{8}$/.test(key) && Array.isArray(value?.sessionIds) && value.sessionIds.length > 0
        && value.sessionIds.every((id) => typeof id === 'string') && Number.isInteger(value.checksum)) {
        out[key] = { sessionIds: value.sessionIds, checksum: value.checksum };
      }
    });
  } catch {
    // Without a ledger a recording is fetched again; none is deleted by mistake.
  }
  return out;
}

export class FileBoardFiles implements BoardFiles {
  private get root(): Directory {
    return new Directory(Paths.document, FOLDER);
  }

  private folder(key: string): Directory {
    return new Directory(this.root, key);
  }

  private file(key: string, index: number): File {
    return new File(this.folder(key), `${index}.bin`);
  }

  async sectors(key: string): Promise<Uint8Array[]> {
    const out: Uint8Array[] = [];
    for (;;) {
      const file = this.file(key, out.length);
      const image = file.exists ? unpack(await file.bytes()) : null;
      if (image === null) {
        return out;
      }
      out.push(image);
    }
  }

  async writeSector(key: string, index: number, image: Uint8Array): Promise<void> {
    const folder = this.folder(key);
    if (!folder.exists) {
      folder.create({ intermediates: true });
    }
    const file = this.file(key, index);
    file.create({ overwrite: true });
    await file.write(pack(image));
  }

  async removeSectors(key: string): Promise<void> {
    const folder = this.folder(key);
    if (folder.exists) {
      folder.delete();
    }
  }

  async ledger(): Promise<Ledger> {
    const file = new File(this.root, LEDGER_FILE);
    return file.exists ? parseLedger(await file.text()) : {};
  }

  async setSaved(key: string, saved: SavedRecording | null): Promise<void> {
    const ledger = await this.ledger();
    if (saved === null) {
      delete ledger[key];
    } else {
      ledger[key] = saved;
    }
    if (!this.root.exists) {
      this.root.create({ intermediates: true });
    }
    const temporary = new File(this.root, `${LEDGER_FILE}.tmp`);
    temporary.create({ overwrite: true });
    await temporary.write(JSON.stringify(ledger));
    await temporary.move(new File(this.root, LEDGER_FILE), { overwrite: true });
  }
}

/** The same without files, for the web preview and tests. */
export class MemoryBoardFiles implements BoardFiles {
  readonly files = new Map<string, Uint8Array>();

  private ledgerText = '{}';

  async sectors(key: string): Promise<Uint8Array[]> {
    const out: Uint8Array[] = [];
    for (;;) {
      const bytes = this.files.get(`${key}/${out.length}`);
      const image = bytes === undefined ? null : unpack(bytes);
      if (image === null) {
        return out;
      }
      out.push(image);
    }
  }

  async writeSector(key: string, index: number, image: Uint8Array): Promise<void> {
    this.files.set(`${key}/${index}`, pack(image));
  }

  async removeSectors(key: string): Promise<void> {
    [...this.files.keys()].filter((name) => name.startsWith(`${key}/`)).forEach((name) => this.files.delete(name));
  }

  async ledger(): Promise<Ledger> {
    return parseLedger(this.ledgerText);
  }

  async setSaved(key: string, saved: SavedRecording | null): Promise<void> {
    const ledger = await this.ledger();
    if (saved === null) {
      delete ledger[key];
    } else {
      ledger[key] = saved;
    }
    this.ledgerText = JSON.stringify(ledger);
  }
}
