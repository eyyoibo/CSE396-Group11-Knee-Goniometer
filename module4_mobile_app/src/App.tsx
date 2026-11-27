/**
 * @file App.tsx
 * @brief Diz Goniyometresi Mobil Uygulama Ana Giris Noktasi
 *
 * Proje Ekibi: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin
 * Akademik Danisman: Prof. Dr. Erkan Zergeroglu
 */

import React, { useState } from 'react';
import { StyleSheet, View, Text, TouchableOpacity } from 'react-native';
import { SafeAreaProvider, SafeAreaView } from 'react-native-safe-area-context';
import { StatusBar } from 'expo-status-bar';

import { ConnectionState } from './data/DataSource';
import { DashboardScreen } from './screens/DashboardScreen';
import { TelemetryProvider, useTelemetry } from './state/TelemetryContext';

// TODO: Ekran bilesenlerini import et
// import { ControlScreen } from './screens/ControlScreen';

const STATE_LABELS: Record<ConnectionState, string> = {
  DISCONNECTED: 'Bagli Degil',
  SCANNING: 'Taraniyor',
  CONNECTING: 'Baglaniyor',
  CONNECTED: 'Bagli',
};

export default function App() {
  // Kontrol ekrani (Z/S/P) gelene kadar sahte cihaza otomatik baglanip akisi baslatir.
  return (
    <SafeAreaProvider>
      <TelemetryProvider autoStart>
        <AppShell />
      </TelemetryProvider>
    </SafeAreaProvider>
  );
}

function AppShell() {
  const [activeTab, setActiveTab] = useState<'dashboard' | 'control' | 'history'>('dashboard');
  const { client, connectionState } = useTelemetry();

  const badgeStyle = connectionState === 'CONNECTED'
    ? styles.connected
    : connectionState === 'DISCONNECTED'
      ? styles.disconnected
      : styles.pending;

  return (
    <SafeAreaView style={styles.container}>
      <StatusBar style="light" />

      {/* Baslik ve Baglanti Durumu */}
      <View style={styles.header}>
        <Text style={styles.title}>Diz Goniyometresi</Text>
        <View style={styles.headerRight}>
          {client.sourceKind === 'mock' && (
            <Text style={styles.simulationTag}>SIMULASYON</Text>
          )}
          <View style={[styles.statusBadge, badgeStyle]}>
            <Text style={styles.statusText}>{STATE_LABELS[connectionState]}</Text>
          </View>
        </View>
      </View>

      {/* Ekran Icerik Alani */}
      <View style={styles.content}>
        {activeTab === 'dashboard' && <DashboardScreen />}
        {activeTab === 'control' && (
          <View style={styles.placeholderContainer}>
            <Text style={styles.placeholderText}>[ControlScreen: Z/S/P Butonlari & Sifir Kalibrasyonu]</Text>
            {/* TODO: <ControlScreen /> bilesenini yerlestir */}
          </View>
        )}
        {activeTab === 'history' && (
          <View style={styles.placeholderContainer}>
            <Text style={styles.placeholderText}>[HistoryScreen: Gecmis Seans Kayitlari & CSV Paylasma]</Text>
          </View>
        )}
      </View>

      {/* Alt Sekme Navigasyonu */}
      <View style={styles.tabBar}>
        <TouchableOpacity
          style={[styles.tabButton, activeTab === 'dashboard' && styles.activeTab]}
          onPress={() => setActiveTab('dashboard')}
        >
          <Text style={styles.tabText}>Gosterge</Text>
        </TouchableOpacity>
        <TouchableOpacity
          style={[styles.tabButton, activeTab === 'control' && styles.activeTab]}
          onPress={() => setActiveTab('control')}
        >
          <Text style={styles.tabText}>Kontrol</Text>
        </TouchableOpacity>
        <TouchableOpacity
          style={[styles.tabButton, activeTab === 'history' && styles.activeTab]}
          onPress={() => setActiveTab('history')}
        >
          <Text style={styles.tabText}>Gecmis</Text>
        </TouchableOpacity>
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
