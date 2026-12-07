/**
 * @file TabBar.tsx
 * @brief Bottom navigation: icon + label, the active tab in the action colour.
 */

import React from 'react';
import { Pressable, StyleSheet, Text, View } from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';

import { palette, space, type } from '../theme';
import { Icon, IconName } from './ui/Icon';

export type TabKey = 'live' | 'motion' | 'device' | 'history' | 'settings';

export const TABS: { key: TabKey; label: string; icon: IconName }[] = [
  { key: 'live', label: 'Live', icon: 'live' },
  { key: 'motion', label: 'Motion', icon: 'motion' },
  { key: 'device', label: 'Device', icon: 'device' },
  { key: 'history', label: 'History', icon: 'history' },
  { key: 'settings', label: 'Settings', icon: 'settings' },
];

export const TabBar: React.FC<{ active: TabKey; onChange: (tab: TabKey) => void }> = ({ active, onChange }) => {
  const insets = useSafeAreaInsets();
  return (
    <View style={[styles.bar, { paddingBottom: Math.max(insets.bottom, space.xs) }]} accessibilityRole="tablist">
      {TABS.map((tab) => {
        const selected = tab.key === active;
        const color = selected ? palette.action : palette.muted;
        return (
          <Pressable
            key={tab.key}
            onPress={() => onChange(tab.key)}
            style={styles.tab}
            accessibilityRole="tab"
            accessibilityState={{ selected }}
            accessibilityLabel={tab.label}
            testID={`tab-${tab.key}`}
          >
            <View style={[styles.indicator, selected && { backgroundColor: palette.action }]} />
            <Icon name={tab.icon} size={22} color={color} />
            <Text style={[styles.label, { color }]} numberOfLines={1}>{tab.label}</Text>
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
    borderTopWidth: StyleSheet.hairlineWidth,
    borderTopColor: palette.line,
  },
  tab: {
    flex: 1,
    alignItems: 'center',
    justifyContent: 'center',
    paddingTop: 6,
    paddingBottom: 4,
    minHeight: 54,
    gap: 2,
  },
  indicator: {
    position: 'absolute',
    top: 0,
    width: 28,
    height: 2,
    borderRadius: 1,
    backgroundColor: 'transparent',
  },
  label: {
    ...type.small,
    fontSize: 11,
  },
});
