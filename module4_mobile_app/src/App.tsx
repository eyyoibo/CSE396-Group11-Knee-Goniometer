/**
 * @file App.tsx
 * @brief Mobile Application Entry Point - Dual-Encoder Knee Goniometer
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut
 */

import React, { useState } from 'react';
import { StyleSheet, View, Text, TouchableOpacity } from 'react-native';
import { SafeAreaProvider, SafeAreaView } from 'react-native-safe-area-context';
import { StatusBar } from 'expo-status-bar';

import { ConnectionState } from './data/DataSource';
import { ConnectionScreen } from './screens/ConnectionScreen';
import { ControlScreen } from './screens/ControlScreen';
import { DashboardScreen } from './screens/DashboardScreen';
import { TelemetryProvider, useTelemetry } from './state/TelemetryContext';

const STATE_LABELS: Record<ConnectionState, string> = {
  DISCONNECTED: 'Disconnected',
  SCANNING: 'Scanning',
  CONNECTING: 'Connecting',
  CONNECTED: 'Connected',
  RECONNECTING: 'Reconnecting',
};

type Tab = 'connect' | 'dashboard' | 'control' | 'history';

const TABS: { key: Tab; label: string }[] = [
  { key: 'connect', label: 'Connect' },
  { key: 'dashboard', label: 'Dashboard' },
  { key: 'control', label: 'Control' },
  { key: 'history', label: 'History' },
];

export default function App() {
  return (
    <SafeAreaProvider>
      <TelemetryProvider>
        <AppShell />
      </TelemetryProvider>
    </SafeAreaProvider>
  );
}

function AppShell() {
  const [activeTab, setActiveTab] = useState<Tab>('connect');
  const { client, connectionState } = useTelemetry();

  const badgeStyle = connectionState === 'CONNECTED'
    ? styles.connected
    : connectionState === 'DISCONNECTED'
      ? styles.disconnected
      : styles.pending;

  return (
    <SafeAreaView style={styles.container}>
      <StatusBar style="light" />

      {/* Header and connection status */}
      <View style={styles.header}>
        <Text style={styles.title}>Knee Goniometer</Text>
        <View style={styles.headerRight}>
          {client.sourceKind === 'mock' && (
            <Text style={styles.simulationTag}>SIMULATION</Text>
          )}
          <View style={[styles.statusBadge, badgeStyle]}>
            <Text style={styles.statusText}>{STATE_LABELS[connectionState]}</Text>
          </View>
        </View>
      </View>

      {/* Screen content */}
      <View style={styles.content}>
        {activeTab === 'connect' && <ConnectionScreen />}
        {activeTab === 'dashboard' && <DashboardScreen />}
        {activeTab === 'control' && <ControlScreen />}
        {activeTab === 'history' && (
          <View style={styles.placeholderContainer}>
            <Text style={styles.placeholderText}>[HistoryScreen: Cached Session Records & CSV Export]</Text>
          </View>
        )}
      </View>

      {/* Bottom tab bar */}
      <View style={styles.tabBar}>
        {TABS.map((tab) => (
          <TouchableOpacity
            key={tab.key}
            style={[styles.tabButton, activeTab === tab.key && styles.activeTab]}
            onPress={() => setActiveTab(tab.key)}
            accessibilityRole="tab"
            accessibilityState={{ selected: activeTab === tab.key }}
          >
            <Text style={styles.tabText}>{tab.label}</Text>
          </TouchableOpacity>
        ))}
      </View>
    </SafeAreaView>
  );
}

const styles = StyleSheet.create({
  container: {
    flex: 1,
    backgroundColor: '#121212',
  },
  header: {
    flexDirection: 'row',
    justifyContent: 'space-between',
    alignItems: 'center',
    paddingHorizontal: 16,
    paddingVertical: 12,
    borderBottomWidth: 1,
    borderBottomColor: '#262626',
  },
  title: {
    fontSize: 18,
    fontWeight: 'bold',
    color: '#FFFFFF',
  },
  statusBadge: {
    paddingHorizontal: 8,
    paddingVertical: 4,
    borderRadius: 6,
  },
  connected: {
    backgroundColor: '#2E7D32',
  },
  disconnected: {
    backgroundColor: '#C62828',
  },
  pending: {
    backgroundColor: '#F57C00',
  },
  headerRight: {
    flexDirection: 'row',
    alignItems: 'center',
  },
  simulationTag: {
    color: '#FFB74D',
    fontSize: 10,
    fontWeight: 'bold',
    letterSpacing: 1,
    marginRight: 8,
  },
  statusText: {
    color: '#FFFFFF',
    fontSize: 12,
    fontWeight: '600',
  },
  content: {
    flex: 1,
    padding: 16,
  },
  placeholderContainer: {
    flex: 1,
    justifyContent: 'center',
    alignItems: 'center',
  },
  placeholderText: {
    color: '#888888',
    textAlign: 'center',
    fontSize: 14,
  },
  tabBar: {
    flexDirection: 'row',
    height: 56,
    borderTopWidth: 1,
    borderTopColor: '#262626',
    backgroundColor: '#1E1E1E',
  },
  tabButton: {
    flex: 1,
    justifyContent: 'center',
    alignItems: 'center',
  },
  activeTab: {
    borderTopWidth: 2,
    borderTopColor: '#00B4D8',
  },
  tabText: {
    color: '#E0E0E0',
    fontSize: 13,
  },
});
