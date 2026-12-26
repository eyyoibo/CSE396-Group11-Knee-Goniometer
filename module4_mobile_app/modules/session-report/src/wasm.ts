/**
 * @file wasm.ts
 * @brief Calls kg_report_from_csv() in the WebAssembly build.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { CreateReport } from './SessionReport';

interface Exports {
  memory: WebAssembly.Memory;
  _initialize(): void;
  malloc(size: number): number;
  free(address: number): void;
  kg_report_from_csv(
    kind: number, csv: number, csvLength: number, header: number, headerLength: number,
    folder: number, data: number, size: number,
  ): number;
}

/** WASI error number: there are no files. */
const EBADF = 8;

export function loadReportWasm(bytes: Uint8Array<ArrayBuffer>): CreateReport {
  let c: Exports;
  const view = () => new DataView(c.memory.buffer);
  const noFile = () => EBADF;
  const system = {
    environ_get: () => 0,
    environ_sizes_get: (count: number, size: number) => {
      view().setUint32(count, 0, true);
      view().setUint32(size, 0, true);
      return 0;
    },
    /** For the date of creation in the workbook. */
    clock_time_get: (_id: number, _precision: bigint, time: number) => {
      view().setBigUint64(time, BigInt(Date.now()) * 1000000n, true);
      return 0;
    },
    fd_close: noFile,
    fd_fdstat_get: noFile,
    fd_fdstat_set_flags: noFile,
    fd_prestat_get: noFile,
    fd_prestat_dir_name: noFile,
    fd_read: noFile,
    fd_seek: noFile,
    fd_write: noFile,
    path_open: noFile,
    proc_exit: (code: number) => {
      throw new Error(`The report stopped with code ${code}.`);
    },
  };
  c = new WebAssembly.Instance(new WebAssembly.Module(bytes), { wasi_snapshot_preview1: system })
    .exports as unknown as Exports;
  c._initialize();

  const allocate = (size: number) => {
    const address = c.malloc(size);
    if (address === 0) {
      throw new Error('There is not enough memory for the report.');
    }
    return address;
  };
  const textAt = (address: number) => {
    const memory = new Uint8Array(c.memory.buffer);
    return new TextDecoder().decode(memory.slice(address, memory.indexOf(0, address)));
  };

  return async (kind, csv, header) => {
    const used: number[] = [];
    const put = (text: string): [number, number] => {
      const utf8 = new TextEncoder().encode(text);
      const address = allocate(utf8.length + 1);
      used.push(address);
      new Uint8Array(c.memory.buffer).set(utf8, address);
      return [address, utf8.length];
    };
    try {
      const result = allocate(8);
      used.push(result);
      const error = c.kg_report_from_csv(kind, ...put(csv), ...put(header), 0, result, result + 4);
      if (error !== 0) {
        throw new Error(textAt(error));
      }
      const data = view().getUint32(result, true);
      used.push(data);
      return new Uint8Array(c.memory.buffer).slice(data, data + view().getUint32(result + 4, true));
    } finally {
      used.forEach((address) => c.free(address));
    }
  };
}
