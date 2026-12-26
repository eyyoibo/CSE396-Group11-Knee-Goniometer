/**
 * @file Text.test.tsx
 * @brief The font of the app: Arial where it exists, the system font on Android.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { render, screen } from '@testing-library/react-native';
import React from 'react';
import { Platform } from 'react-native';

import { font } from '../../theme';
import { WEB_FONT } from '../../theme/palette';
import { pageHtml } from '../../web/pageHtml';
import { Text } from '../ui/Text';

it('gives every text the font and keeps its style', async () => {
  await render(<Text style={{ fontSize: 20 }}>Knee</Text>);
  expect(Platform.OS).toBe('ios');
  expect(font).toBe('Arial');
  expect(screen.getByText('Knee')).toHaveStyle({ fontFamily: 'Arial', fontSize: 20 });
});

it('uses Arial in the web pages, or a font with the same widths', () => {
  expect(WEB_FONT).toMatch(/^Arial, "Liberation Sans"/);
  expect(pageHtml('', 'Page')).toContain(`font-family: ${WEB_FONT}`);
});
