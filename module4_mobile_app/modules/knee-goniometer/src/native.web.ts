/**
 * @file native.web.ts
 * @brief libkg in the web build and in the tests: the same C code as WebAssembly.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { KG_WASM_BASE64 } from './generated/kgWasm';
import { LibKg } from './LibKg';
import { loadWasm } from './wasm';

const bytes = Uint8Array.from(atob(KG_WASM_BASE64), (ch) => ch.charCodeAt(0));

export const libkg: LibKg = loadWasm(bytes);
