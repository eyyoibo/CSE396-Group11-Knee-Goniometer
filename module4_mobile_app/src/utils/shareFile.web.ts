/**
 * @file shareFile.web.ts
 * @brief The web version has no share sheet: the browser downloads the file.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import type { SharedFile } from './shareFile';

export function cleanSharedFiles(): void {
  // Nothing is left behind here.
}

export async function shareFile({ fileName, mimeType, data }: SharedFile): Promise<void> {
  const url = URL.createObjectURL(new Blob([data as Uint8Array<ArrayBuffer>], { type: mimeType }));
  const link = document.createElement('a');
  link.href = url;
  link.download = fileName;
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(url), 10_000);
}
