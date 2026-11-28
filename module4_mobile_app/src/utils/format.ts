/**
 * @file format.ts
 * @brief Formatting of values shown on screen.
 */

const pad2 = (n: number) => String(n).padStart(2, '0');

/** Formats a wall-clock time (epoch ms) as local "YYYY-MM-DD HH:MM". */
export function formatDateTime(epochMs: number): string {
  const d = new Date(epochMs);
  return `${d.getFullYear()}-${pad2(d.getMonth() + 1)}-${pad2(d.getDate())} `
    + `${pad2(d.getHours())}:${pad2(d.getMinutes())}`;
}

/** Formats a duration as "HH:MM:SS" (docs/SCREENS.md session stopwatch). */
export function formatDuration(ms: number): string {
  const totalSeconds = Number.isFinite(ms) && ms > 0 ? Math.floor(ms / 1000) : 0;
  const hours = Math.floor(totalSeconds / 3600);
  const minutes = Math.floor((totalSeconds % 3600) / 60);
  const seconds = totalSeconds % 60;
  return `${pad2(hours)}:${pad2(minutes)}:${pad2(seconds)}`;
}
