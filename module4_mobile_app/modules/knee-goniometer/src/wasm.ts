/**
 * @file wasm.ts
 * @brief Calls the WebAssembly build of libkg like the Android module.
 *
 * WebAssembly sees only its own memory, so each call copies the arrays in and
 * back out. That is too slow for a phone but not for a test or a computer.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { LibKg } from './LibKg';

type Argument = number | Float64Array | Uint8Array;

const PREFIX = 'kg_mobile_';

export function loadWasm(bytes: Uint8Array<ArrayBuffer>): LibKg {
  // libkg writes no files; the C library only asks for these functions.
  const none = () => 0;
  const instance = new WebAssembly.Instance(new WebAssembly.Module(bytes), {
    wasi_snapshot_preview1: { fd_close: none, fd_seek: none, fd_write: none },
  });
  const { exports } = instance;
  const memory = exports.memory as WebAssembly.Memory;
  const heapStart = Math.ceil(((exports.__heap_base as WebAssembly.Global).value as number) / 16) * 16;
  (exports._initialize as () => void)();

  const call = (run: (...args: number[]) => number | undefined, args: Argument[]) => {
    let end = heapStart;
    const plain = args.map((arg) => {
      if (typeof arg === 'number') {
        return arg;
      }
      const address = end;
      end += Math.ceil(arg.byteLength / 8) * 8;
      return address;
    });
    const missing = end - memory.buffer.byteLength;
    if (missing > 0) {
      memory.grow(Math.ceil(missing / 65536));
    }
    const heap = new Uint8Array(memory.buffer);
    const arrays = args.flatMap((arg, i) => (typeof arg === 'number' ? [] : [{
      own: new Uint8Array(arg.buffer, arg.byteOffset, arg.byteLength), address: plain[i],
    }]));
    arrays.forEach(({ own, address }) => heap.set(own, address));
    const result = run(...plain);
    arrays.forEach(({ own, address }) => own.set(heap.subarray(address, address + own.length)));
    return result;
  };

  const functions: Record<string, (...args: Argument[]) => number | undefined> = {};
  Object.entries(exports).forEach(([name, value]) => {
    if (name.startsWith(PREFIX)) {
      const key = name.slice(PREFIX.length).replace(/_(\w)/g, (_, letter: string) => letter.toUpperCase());
      functions[key] = (...args) => call(value as (...args: number[]) => number, args);
    }
  });
  return functions as unknown as LibKg;
}
