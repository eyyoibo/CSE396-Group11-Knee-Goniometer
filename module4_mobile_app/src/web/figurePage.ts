/**
 * @file figurePage.ts
 * @brief The HTML document of the 3D figure: the page script with its character.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { FIGURE_CHARACTER, FIGURE_SHADERS, FIGURE_WASM } from '../generated/figureAssets';
import { FIGURE3D_JS } from '../generated/webBundles';
import { pageHtml } from './pageHtml';

let html: string | null = null;

/** About 1 MB, so it is put together once, when a 3D figure is first shown. */
export function figurePage(): string {
  html ??= pageHtml(
    `window.FIGURE_ASSETS = ${JSON.stringify({
      wasm: FIGURE_WASM, character: FIGURE_CHARACTER, shaders: FIGURE_SHADERS,
    }).replaceAll('</', '<\\/')};</script><script>${FIGURE3D_JS}`,
    '3D figure',
  );
  return html;
}
