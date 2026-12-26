/**
 * @file pickFile.ts
 * @brief Lets the user choose a file and reads it.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { File } from 'expo-file-system';

export interface PickedFile {
  name: string;
  data: Uint8Array;
}

/** null if the user chose none. A file longer than `limit` is not read; it is refused with an error. */
export async function pickFile(limit: number): Promise<PickedFile | null> {
  // Android does not know the type of our own files, so all of them are offered.
  const picked = await File.pickFileAsync({ mimeTypes: ['*/*'] });
  if (picked.canceled) {
    return null;
  }
  const file = picked.result;
  if (file.size > limit) {
    throw new Error(`${file.name} is too long for a movement.`);
  }
  return { name: file.name, data: await file.bytes() };
}
