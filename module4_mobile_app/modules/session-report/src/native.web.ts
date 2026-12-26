/**
 * @file native.web.ts
 * @brief The reports in the web build and in the tests: the same C code as WebAssembly.
 *
 * The WebAssembly file is large, so it is unpacked with the first report.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { CreateReport } from './SessionReport';
import { loadReportWasm } from './wasm';

let loaded: CreateReport | null = null;

function load(): CreateReport {
  // eslint-disable-next-line @typescript-eslint/no-require-imports
  const { REPORT_WASM_BASE64 } = require('./generated/reportWasm') as typeof import('./generated/reportWasm');
  return loadReportWasm(Uint8Array.from(atob(REPORT_WASM_BASE64), (ch) => ch.charCodeAt(0)));
}

export const createReport: CreateReport = async (kind, csv, header) => {
  loaded ??= load();
  return loaded(kind, csv, header);
};
