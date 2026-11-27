/**
 * @file gauge.ts
 * @brief Aci kadraninin araligi ve renk bolgeleri.
 *
 * Aralik 0-150 derece (issue #20 ve kod iskeleti ile uyumlu).
 * ACIK KARAR: Renk bolgelerinin sinirlari ve klinik anlami ekip/danisman
 * karari bekliyor. Simdilik kod iskeletindeki tanim kullaniliyor;
 * SCREENS.md'deki 0-180 derecelik tanim farklidir.
 */

export const GAUGE_MIN_DEG = 0;
export const GAUGE_MAX_DEG = 150;

/** Kadrandaki kucuk ve buyuk cizgi araliklari (derece). */
export const GAUGE_MINOR_TICK_DEG = 10;
export const GAUGE_MAJOR_TICK_DEG = 30;

export interface GaugeZone {
  from: number;
  to: number;
  color: string;
}

export const GAUGE_ZONES: readonly GaugeZone[] = [
  { from: 0, to: 30, color: '#C62828' },
  { from: 30, to: 120, color: '#2E7D32' },
  { from: 120, to: 150, color: '#F9A825' },
];
