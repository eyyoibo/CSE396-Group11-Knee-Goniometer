/**
 * @file pickFile.web.ts
 * @brief The web version of pickFile.ts: the file dialog of the browser.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import type { PickedFile } from './pickFile';

export function pickFile(limit: number): Promise<PickedFile | null> {
  return new Promise((resolve, reject) => {
    const input = document.createElement('input');
    input.type = 'file';
    input.oncancel = () => resolve(null);
    input.onchange = () => {
      const file = input.files?.[0];
      if (file === undefined) {
        resolve(null);
      } else if (file.size > limit) {
        reject(new Error(`${file.name} is too long for a movement.`));
      } else {
        file.arrayBuffer().then((data) => resolve({ name: file.name, data: new Uint8Array(data) }), reject);
      }
    };
    input.click();
  });
}
