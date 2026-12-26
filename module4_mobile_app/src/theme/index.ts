/**
 * @file index.ts
 * @brief Design tokens: colours, type scale and spacing.
 *
 * Arial throughout, as in the desktop program; bold weights for values,
 * tabular figures so read-outs do not jitter.
 */

import { Platform, TextStyle } from 'react-native';

import { palette, WEB_FONT } from './palette';

export { palette } from './palette';

/**
 * Font of all texts, also in drawings (svgFont). Android has no Arial and its licence does not
 * allow us to bundle it, so Android keeps its system font (Roboto).
 */
export const font = Platform.select({ web: WEB_FONT, ios: 'Arial' });
export const svgFont = font;

const tabular: TextStyle['fontVariant'] = ['tabular-nums'];

export const type = {
  readout: { fontSize: 44, lineHeight: 50, fontWeight: 'bold', fontVariant: tabular, color: palette.text },
  readoutSmall: { fontSize: 26, lineHeight: 30, fontWeight: 'bold', fontVariant: tabular, color: palette.text },
  title: { fontSize: 18, lineHeight: 24, fontWeight: 'bold', color: palette.text },
  heading: { fontSize: 15, lineHeight: 20, fontWeight: '600', color: palette.text },
  body: { fontSize: 15, lineHeight: 21, color: '#E0E0E0' },
  label: { fontSize: 13, lineHeight: 18, fontWeight: '600', color: palette.muted },
  value: { fontSize: 15, lineHeight: 20, fontWeight: '600', fontVariant: tabular, color: palette.text },
  small: { fontSize: 12, lineHeight: 16, color: palette.faint },
} satisfies Record<string, TextStyle>;

export const space = {
  xs: 4,
  s: 8,
  m: 12,
  l: 16,
  xl: 24,
  xxl: 32,
} as const;

export const radius = {
  panel: 8,
  control: 8,
  pill: 999,
} as const;

/** Minimum touch target (Android and iOS guidance). */
export const TOUCH = 44;
