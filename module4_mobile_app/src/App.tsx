/**
 * @file App.tsx
 * @brief Mobile Application Entry Point - Dual-Encoder Knee Goniometer
 *
 * Shell: the header on top (title, connection badge, stream rate, recording),
 * six screens and the tab bar (Connect, Dashboard, Camera, Movements, History,
 * Settings). Screens stay mounted once opened, so a chart, the camera or a form keeps its state when the user switches tabs;
 * heavy views (camera, 3D) pause while their tab is hidden.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { StatusBar } from 'expo-status-bar';
import React, { useEffect, useState } from 'react';
import { StyleSheet, View } from 'react-native';
import { SafeAreaProvider, SafeAreaView } from 'react-native-safe-area-context';

import { LinkStrip } from './components/LinkStrip';
import { TabBar, TabKey } from './components/TabBar';
import { DeviceScreen } from './screens/DeviceScreen';
import { HistoryScreen } from './screens/HistoryScreen';
import { LiveScreen } from './screens/LiveScreen';
import { MotionScreen } from './screens/MotionScreen';
import { MovementsScreen } from './screens/MovementsScreen';
import { SettingsScreen } from './screens/SettingsScreen';
import { Text } from './components/ui/Text';
import { MotionProvider, useMotion } from './state/MotionContext';
import { PeopleProvider } from './state/PeopleContext';
import { TelemetryProvider, useTelemetry } from './state/TelemetryContext';
import { palette, space, type } from './theme';
import { useKeepAwake } from './utils/keepAwake';
import { cleanSharedFiles } from './utils/shareFile';

export default function App() {
  return (
    <SafeAreaProvider>
      <TelemetryProvider>
        <PeopleProvider>
          <MotionProvider>
            <AppShell />
          </MotionProvider>
        </PeopleProvider>
      </TelemetryProvider>
    </SafeAreaProvider>
  );
}

/** Nobody touches the phone while it records or films. */
const StayAwake: React.FC = () => (useKeepAwake('measurement') ? null : (
  <Text style={[type.small, styles.awake]}>This phone may switch its screen off, which ends the recording.</Text>
));

export function AppShell({ initialTab = 'live' }: { initialTab?: TabKey }) {
  const [active, setActive] = useState<TabKey>(initialTab);
  const [visited, setVisited] = useState<Set<TabKey>>(() => new Set([initialTab]));

  const { isRecording } = useTelemetry();
  const { source } = useMotion();

  // Copies of shared files that an earlier start left behind.
  useEffect(cleanSharedFiles, []);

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
      {(isRecording || source === 'phone') && <StayAwake />}
      <View style={styles.content}>
        {screen('live', <LiveScreen active={active === 'live'} onOpenDevice={() => open('device')} />)}
        {screen('motion', <MotionScreen active={active === 'motion'} />)}
        {screen('movements', <MovementsScreen />)}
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
  awake: {
    paddingHorizontal: space.l,
    paddingVertical: space.xs,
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
