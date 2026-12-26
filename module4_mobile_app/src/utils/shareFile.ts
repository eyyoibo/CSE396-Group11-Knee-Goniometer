/**
 * @file shareFile.ts
 * @brief Hands a file to the share sheet of the phone.
 *
 * The app that receives the file may read it some time after the share sheet
 * has closed. The copy is therefore deleted a minute later, and whatever is left
 * of an earlier one when the app starts or shares again: a report can hold the
 * name of a person.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Directory, File, Paths } from 'expo-file-system';
import * as Sharing from 'expo-sharing';

export interface SharedFile {
  fileName: string;
  mimeType: string;
  data: Uint8Array;
}

const FOLDER = 'shared';
const KEEP_MS = 60_000;

const folder = () => new Directory(Paths.cache, FOLDER);

/** Deletes the copies of shared files. */
export function cleanSharedFiles(): void {
  const old = folder();
  if (old.exists) {
    old.delete();
  }
}

/** Resolves when the share sheet has closed. */
export async function shareFile({ fileName, mimeType, data }: SharedFile): Promise<void> {
  if (!(await Sharing.isAvailableAsync())) {
    throw new Error('Sharing is not available on this device.');
  }
  cleanSharedFiles();
  const target = folder();
  target.create({ intermediates: true });
  const file = new File(target, fileName);
  file.create();
  await file.write(data);
  try {
    await Sharing.shareAsync(file.uri, { mimeType, dialogTitle: `Export ${fileName}` });
  } finally {
    setTimeout(() => {
      if (file.exists) {
        file.delete();
      }
    }, KEEP_MS);
  }
}
