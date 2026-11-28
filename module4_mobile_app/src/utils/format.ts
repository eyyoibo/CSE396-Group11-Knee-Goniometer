/**
 * @file format.ts
 * @brief Formatting of values shown on screen.
 */

const pad2 = (n: number) => String(n).padStart(2, '0');

/** Formats a duration as "HH:MM:SS" (docs/SCREENS.md session stopwatch). */
export function formatDuration(ms: number): string {
  const totalSeconds = Number.isFinite(ms) && ms > 0 ? Math.floor(ms / 1000) : 0;
  const hours = Math.floor(totalSeconds / 3600);
  const minutes = Math.floor((totalSeconds % 3600) / 60);
  const seconds = totalSeconds % 60;
  return `${pad2(hours)}:${pad2(minutes)}:${pad2(seconds)}`;
}
