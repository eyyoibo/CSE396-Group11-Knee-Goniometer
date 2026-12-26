/**
 * @file Text.tsx
 * @brief Text in the font of the app (theme/index.ts). Every screen uses it
 *        instead of the one of React Native.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React from 'react';
// eslint-disable-next-line no-restricted-imports -- the only place that may
import { Text as NativeText, TextProps } from 'react-native';

import { font } from '../../theme';

const family = { fontFamily: font };

export const Text: React.FC<TextProps> = ({ style, ...rest }) => <NativeText {...rest} style={[family, style]} />;
