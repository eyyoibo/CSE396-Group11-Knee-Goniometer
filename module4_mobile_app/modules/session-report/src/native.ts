/**
 * @file native.ts
 * @brief The reports on the phone: the Android module of android/.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { requireOptionalNativeModule } from 'expo';

import { CreateReport } from './SessionReport';

const nativeModule = requireOptionalNativeModule<{ create: CreateReport }>('SessionReport');

export const createReport: CreateReport = async (kind, csv, header) => {
  if (nativeModule === null) {
    throw new Error('This app does not contain the reports: install the APK or a development build (see README.md).');
  }
  return nativeModule.create(kind, csv, header);
};
