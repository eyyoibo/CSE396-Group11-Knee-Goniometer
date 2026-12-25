/**
 * @file native.ts
 * @brief libkg on the phone: the Android module of android/.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { requireOptionalNativeModule } from 'expo';

import { LibKg } from './LibKg';

function load(): LibKg {
  const module = requireOptionalNativeModule<LibKg>('KneeGoniometer');
  if (module === null) {
    throw new Error(
      'This app does not contain libkg. Expo Go cannot load it: install the APK or a development build (see README.md).',
    );
  }
  return module;
}

export const libkg: LibKg = load();
