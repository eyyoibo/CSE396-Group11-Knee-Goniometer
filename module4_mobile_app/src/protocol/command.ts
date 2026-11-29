/**
 * @file command.ts
 * @brief Encodes the Z/S/P control commands into bytes.
 */

import { Command, COMMAND_TERMINATOR } from '../config/protocol';

const COMMANDS: readonly Command[] = ['Z', 'S', 'P'];

export function isCommand(value: string): value is Command {
  return (COMMANDS as readonly string[]).includes(value);
}

/** Converts a command to ASCII bytes (the terminator comes from protocol.ts). */
export function encodeCommand(command: Command): Uint8Array {
  const text = command + COMMAND_TERMINATOR;
  return Uint8Array.from(text, (ch) => ch.charCodeAt(0));
}
