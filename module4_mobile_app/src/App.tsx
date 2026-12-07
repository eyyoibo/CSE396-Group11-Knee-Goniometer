/**
 * @file App.tsx
 * @brief Mobile Application Entry Point - Dual-Encoder Knee Goniometer
 *
 * Shell: the link strip on top (connection, stream rate, loss, recording),
 * five screens and the tab bar. Screens stay mounted once opened, so a
 * chart, the camera or a form keeps its state when the user switches tabs;
 * heavy views (camera, 3D) pause while their tab is hidden.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import {
  Barlow_400Regular,
  Barlow_500Medium,
  Barlow_600SemiBold,
} from '@expo-google-fonts/barlow';
import {
  BarlowSemiCondensed_500Medium,
  BarlowSemiCondensed_600SemiBold,
} from '@expo-google-fonts/barlow-semi-condensed';
import { useFonts } from 'expo-font';
import { StatusBar } from 'expo-status-bar';
import React, { useState } from 'react';
import { StyleSheet, View } from 'react-native';
import { SafeAreaProvider, SafeAreaView } from 'react-native-safe-area-context';

import { LinkStrip } from './components/LinkStrip';
import { TabBar, TabKey } from './components/TabBar';
import { DeviceScreen } from './screens/DeviceScreen';
import { HistoryScreen } from './screens/HistoryScreen';
import { LiveScreen } from './screens/LiveScreen';
import { MotionScreen } from './screens/MotionScreen';
import { SettingsScreen } from './screens/SettingsScreen';
import { MotionProvider } from './state/MotionContext';
import { TelemetryProvider } from './state/TelemetryContext';
import { palette } from './theme';

export default function App() {
  const [fontsLoaded, fontError] = useFonts({
    Barlow_400Regular,
    Barlow_500Medium,
    Barlow_600SemiBold,
    BarlowSemiCondensed_500Medium,
    BarlowSemiCondensed_600SemiBold,
  });
  // Without the fonts the system font is used; never block the app on them.
  if (!fontsLoaded && fontError === null) {
    return <View style={styles.container} />;
  }
  return (
    <SafeAreaProvider>
      <TelemetryProvider>
        <MotionProvider>
          <AppShell />
        </MotionProvider>
      </TelemetryProvider>
    </SafeAreaProvider>
  );
}

export function AppShell({ initialTab = 'live' }: { initialTab?: TabKey }) {
  const [active, setActive] = useState<TabKey>(initialTab);
  const [visited, setVisited] = useState<Set<TabKey>>(() => new Set([initialTab]));

  const open = (tab: TabKey) => {
    setActive(tab);
    setVisited((prev) => (prev.has(tab) ? prev : new Set(prev).add(tab)));
  };

  const screen = (tab: TabKey, node: React.ReactNode) => (visited.has(tab) ? (
    <View key={tab} style={[styles.screen, active !== tab && styles.hidden]} aria-hidden={active !== tab}>
      {node}
    </View>
  ) : null);

  return (
    <SafeAreaView style={styles.container} edges={['top', 'left', 'right']}>
      <StatusBar style="light" />
      <LinkStrip onPress={() => open('device')} />
      <View style={styles.content}>
        {screen('live', <LiveScreen active={active === 'live'} onOpenDevice={() => open('device')} />)}
        {screen('motion', <MotionScreen active={active === 'motion'} />)}
        {screen('device', <DeviceScreen />)}
        {screen('history', <HistoryScreen />)}
        {screen('settings', <SettingsScreen />)}
      </View>
      <TabBar active={active} onChange={open} />
    </SafeAreaView>
  );
}

const styles = StyleSheet.create({
  container: {
    flex: 1,
    backgroundColor: palette.base,
  },
  content: {
    flex: 1,
  },
  screen: {
    position: 'absolute', top: 0, right: 0, bottom: 0, left: 0,
  },
  hidden: {
    display: 'none',
  },
});
