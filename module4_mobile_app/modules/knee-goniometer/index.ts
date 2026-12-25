/**
 * @file index.ts
 * @brief The project's C calculations (libkg) for the app.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { libkg } from './src/native';
import { State } from './src/LibKg';

export * from './src/LibKg';
export { libkg };

/** Memory for a C object of one Kind; its Init function must fill it. */
export function newState(kind: number): State {
  return new Float64Array(Math.ceil(libkg.stateSize(kind) / 8));
}
