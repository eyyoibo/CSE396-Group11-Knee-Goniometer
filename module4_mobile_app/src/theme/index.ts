/**
 * @file index.ts
 * @brief Design tokens: colours, type scale and spacing.
 *
 * One type family, Barlow (a DIN-like grotesque with an instrument feel):
 * Barlow Semi Condensed for the large angle numerals, Barlow for everything
 * else. Numbers use tabular figures so read-outs do not jitter. Sentence
 * case throughout; no all-caps labels.
 */

import { TextStyle } from 'react-native';

import { palette } from './palette';

export { palette } from './palette';

export const fonts = {
  regular: 'Barlow_400Regular',
  medium: 'Barlow_500Medium',
  semibold: 'Barlow_600SemiBold',
  numeral: 'BarlowSemiCondensed_500Medium',
  numeralStrong: 'BarlowSemiCondensed_600SemiBold',
} as const;

const tabular: TextStyle['fontVariant'] = ['tabular-nums'];

/** Type scale (modular, ratio ~1.25 from a 15 px body). */
export const type = {
  readout: { fontFamily: fonts.numeralStrong, fontSize: 54, lineHeight: 58, fontVariant: tabular, color: palette.text },
  readoutSmall: { fontFamily: fonts.numeral, fontSize: 30, lineHeight: 34, fontVariant: tabular, color: palette.text },
  title: { fontFamily: fonts.semibold, fontSize: 20, lineHeight: 26, color: palette.text },
  heading: { fontFamily: fonts.semibold, fontSize: 16, lineHeight: 22, color: palette.text },
  body: { fontFamily: fonts.regular, fontSize: 15, lineHeight: 21, color: palette.text },
  label: { fontFamily: fonts.medium, fontSize: 13, lineHeight: 18, color: palette.muted },
  value: { fontFamily: fonts.medium, fontSize: 15, lineHeight: 20, fontVariant: tabular, color: palette.text },
  small: { fontFamily: fonts.regular, fontSize: 12, lineHeight: 16, color: palette.muted },
} satisfies Record<string, TextStyle>;

export const space = {
  xs: 4,
  s: 8,
  m: 12,
  l: 16,
  xl: 24,
  xxl: 32,
} as const;

/** Radii by role: controls are softer than structural panels. */
export const radius = {
  panel: 6,
  control: 10,
  pill: 999,
} as const;

/** Minimum touch target (Android and iOS guidance). */
export const TOUCH = 44;
