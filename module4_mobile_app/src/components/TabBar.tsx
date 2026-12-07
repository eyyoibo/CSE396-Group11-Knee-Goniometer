/**
 * @file TabBar.tsx
 * @brief Bottom navigation of the original app: text tabs, the active one
 *        marked by a cyan line on top.
 */

import React from 'react';
import { Pressable, StyleSheet, Text, View } from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';

import { palette } from '../theme';

export type TabKey = 'live' | 'motion' | 'device' | 'history' | 'settings';

export const TABS: { key: TabKey; label: string }[] = [
  { key: 'device', label: 'Connect' },
  { key: 'live', label: 'Dashboard' },
  { key: 'motion', label: 'Camera' },
  { key: 'history', label: 'History' },
  { key: 'settings', label: 'Settings' },
];

export const TabBar: React.FC<{ active: TabKey; onChange: (tab: TabKey) => void }> = ({ active, onChange }) => {
  const insets = useSafeAreaInsets();
  return (
    <View style={[styles.bar, { paddingBottom: insets.bottom }]} accessibilityRole="tablist">
      {TABS.map((tab) => {
        const selected = tab.key === active;
        return (
          <Pressable
            key={tab.key}
            onPress={() => onChange(tab.key)}
            style={[styles.tab, selected && styles.tabActive]}
            accessibilityRole="tab"
            accessibilityState={{ selected }}
            accessibilityLabel={tab.label}
            testID={`tab-${tab.key}`}
          >
            <Text style={[styles.label, selected && styles.labelActive]} numberOfLines={1} adjustsFontSizeToFit>
              {tab.label}
            </Text>
          </Pressable>
        );
      })}
    </View>
  );
};

const styles = StyleSheet.create({
  bar: {
    flexDirection: 'row',
    backgroundColor: palette.surface,
    borderTopWidth: 1,
    borderTopColor: palette.surfaceHigh,
  },
  tab: {
    flex: 1,
    height: 56,
    alignItems: 'center',
    justifyContent: 'center',
    borderTopWidth: 2,
    borderTopColor: 'transparent',
  },
  tabActive: {
    borderTopColor: palette.accent,
  },
  label: {
    color: '#E0E0E0',
    fontSize: 12,
    paddingHorizontal: 2,
  },
  labelActive: {
    color: palette.accent,
    fontWeight: 'bold',
  },
});
