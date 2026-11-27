/**
 * @file ui.ts
 * @brief Arayuz guncelleme ayarlari.
 *
 * Paketler 50 Hz gelir; her pakette ekrani yeniden cizmek gereksizdir ve
 * telefonu yorar. Gelen veri bir tamponda tutulur, ekran UI_REFRESH_MS
 * araliklarla guncellenir.
 */

/** Ekran guncelleme araligi (ms). 100 ms = saniyede 10 kare. */
export const UI_REFRESH_MS = 100;

/** Veri hizinin (Hz) hesaplandigi kayan pencere (ms). */
export const RATE_WINDOW_MS = 1000;
