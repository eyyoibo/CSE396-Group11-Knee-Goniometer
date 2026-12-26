/**
 * @file pageHtml.ts
 * @brief Wraps a bundled page script (src/generated/webBundles.ts) in an
 *        HTML document for the web views.
 */

import { palette, WEB_FONT } from '../theme/palette';

const BASE_CSS = `
html, body { margin: 0; padding: 0; width: 100%; height: 100%; overflow: hidden;
  background: ${palette.base}; font-family: ${WEB_FONT}; -webkit-user-select: none; user-select: none;
  -webkit-tap-highlight-color: transparent; }
canvas { display: block; }
#stage { position: fixed; inset: 0; }
#stage video, #stage canvas { position: absolute; inset: 0; width: 100%; height: 100%; object-fit: contain; }
#stage.mirror { transform: scaleX(-1); }
`;

export function pageHtml(script: string, title: string): string {
  return '<!DOCTYPE html><html><head><meta charset="utf-8">'
    + '<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">'
    + `<title>${title}</title><style>${BASE_CSS}</style></head><body>`
    + `<script>${script}</script></body></html>`;
}
