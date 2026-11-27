/**
 * @file command.ts
 * @brief Z/S/P kontrol komutlarinin bayt dizisine donusturulmesi.
 */

import { Command, COMMAND_TERMINATOR } from '../config/protocol';

const COMMANDS: readonly Command[] = ['Z', 'S', 'P'];

export function isCommand(value: string): value is Command {
  return (COMMANDS as readonly string[]).includes(value);
}

/** Komutu ASCII baytlara cevirir (sonlandirici protocol.ts'den gelir). */
export function encodeCommand(command: Command): Uint8Array {
  const text = command + COMMAND_TERMINATOR;
  return Uint8Array.from(text, (ch) => ch.charCodeAt(0));
}
