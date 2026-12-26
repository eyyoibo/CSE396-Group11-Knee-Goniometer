/**
 * @file ViewSwitch.tsx
 * @brief "Side | Front": from where all figures are seen; the choice is kept in the settings.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React from 'react';
import { StyleSheet, View } from 'react-native';

import { useTelemetry } from '../../state/TelemetryContext';
import { Segmented } from '../ui/primitives';

export const ViewSwitch: React.FC = () => {
  const { settings, updateSettings } = useTelemetry();
  return (
    <View style={styles.box}>
      <Segmented<'side' | 'front'>
        testID="figure-from"
        value={settings.fromFront ? 'front' : 'side'}
        onChange={(from) => updateSettings({ fromFront: from === 'front' })}
        options={[{ value: 'side', label: 'Side' }, { value: 'front', label: 'Front' }]}
      />
    </View>
  );
};

const styles = StyleSheet.create({
  box: {
    width: 132,
  },
});
