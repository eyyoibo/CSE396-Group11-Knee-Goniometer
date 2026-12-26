/**
 * @file format.ts
 * @brief Formatting of values shown on screen.
 */

const pad2 = (n: number) => String(n).padStart(2, '0');

/**
 * Formats an angle given in degrees for display in the chosen unit:
 * "45.3°" or "0.791 rad". Invalid values give `fallback`.
 */
export function formatAngle(
  degrees: number,
  unit: 'deg' | 'rad',
  fallback = '--',
): string {
  if (!Number.isFinite(degrees)) {
    return fallback;
  }
  return unit === 'rad'
    ? `${((degrees * Math.PI) / 180).toFixed(3)} rad`
    : `${(Math.round(degrees * 10) / 10 + 0).toFixed(1)}°`; // + 0: without "-0.0"
}

/** Formats a byte count as "512 B", "12.3 KB" or "4.5 MB". */
export function formatBytes(bytes: number): string {
  if (bytes < 1024) {
    return `${bytes} B`;
  }
  if (bytes < 1024 * 1024) {
    return `${(bytes / 1024).toFixed(1)} KB`;
  }
  return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
}

/** Formats a wall-clock time (epoch ms) as local "YYYY-MM-DD HH:MM". */
export function formatDateTime(epochMs: number): string {
  const d = new Date(epochMs);
  return `${d.getFullYear()}-${pad2(d.getMonth() + 1)}-${pad2(d.getDate())} `
    + `${pad2(d.getHours())}:${pad2(d.getMinutes())}`;
}

/** Formats a wall-clock time (epoch ms) as local "HH:MM". */
export function formatTime(epochMs: number): string {
  return formatDateTime(epochMs).slice(-5);
}

/** Formats a duration as "HH:MM:SS" (docs/SCREENS.md session stopwatch). */
export function formatDuration(ms: number): string {
  const totalSeconds = Number.isFinite(ms) && ms > 0 ? Math.floor(ms / 1000) : 0;
  const hours = Math.floor(totalSeconds / 3600);
  const minutes = Math.floor((totalSeconds % 3600) / 60);
  const seconds = totalSeconds % 60;
  return `${pad2(hours)}:${pad2(minutes)}:${pad2(seconds)}`;
}
