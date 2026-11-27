/**
 * @file format.ts
 * @brief Ekranda gosterilen degerlerin bicimlendirilmesi.
 */

const pad2 = (n: number) => String(n).padStart(2, '0');

/** Sureyi "dd:ss" ya da bir saati gecince "s:dd:ss" olarak yazar. */
export function formatDuration(ms: number): string {
  const totalSeconds = Number.isFinite(ms) && ms > 0 ? Math.floor(ms / 1000) : 0;
  const hours = Math.floor(totalSeconds / 3600);
  const minutes = Math.floor((totalSeconds % 3600) / 60);
  const seconds = totalSeconds % 60;
  return hours > 0
    ? `${hours}:${pad2(minutes)}:${pad2(seconds)}`
    : `${pad2(minutes)}:${pad2(seconds)}`;
}
