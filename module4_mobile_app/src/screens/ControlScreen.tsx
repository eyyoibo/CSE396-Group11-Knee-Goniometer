/**
 * @file ControlScreen.tsx
 * @brief Baglanti, uzaktan Z/S/P komutlari ve seans suresi ekrani
 *
 * - Baglan / Baglantiyi Kes
 * - [Z] Sifir kalibrasyonu: yanlislikla basilmasin diye onay penceresi ister.
 * - [S] Akisi baslat, [P] akisi duraklat.
 * - Seans suresi: akis acikken sayar, P ile durur, S ile devam eder.
 *
 * Proje Ekibi: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin
 * Akademik Danisman: Prof. Dr. Erkan Zergeroglu
 */

import React, { useState } from 'react';
import { Alert, ScrollView, StyleSheet, Text, TouchableOpacity, View } from 'react-native';

import { Command, TX_FREQ_HZ } from '../config/protocol';
import { useTelemetry } from '../state/TelemetryContext';
import { formatDuration } from '../utils/format';

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

export const ControlScreen: React.FC = () => {
  const {
    client,
    connectionState,
    isStreaming,
    sessionElapsedMs,
    connect,
    disconnect,
    sendCommand,
  } = useTelemetry();
  const [busy, setBusy] = useState(false);

  const isConnected = connectionState === 'CONNECTED';
  const isTransitioning = connectionState === 'CONNECTING' || connectionState === 'SCANNING';

  /** Islemi calistirir; hata olursa kullaniciya gosterir. */
  const run = async (title: string, action: () => Promise<void>) => {
    setBusy(true);
    try {
      await action();
    } catch (error) {
      Alert.alert(title, errorMessage(error));
    } finally {
      setBusy(false);
    }
  };

  const send = (command: Command) => run(`Komut gonderilemedi (${command})`, () => sendCommand(command));

  const handleConnection = () => {
    if (isConnected) {
      run('Baglanti kesilemedi', disconnect);
    } else {
      run('Baglanilamadi', connect);
    }
  };

  const handleZeroCalibration = () => {
    Alert.alert(
      'Sifir Kalibrasyonu (Z)',
      'Katilimcinin bacaklari duz konumda mi? Mevcut enkoder sayaci 0 derece referansi olarak ayarlanacaktir.',
      [
        { text: 'Iptal', style: 'cancel' },
        { text: 'Sifirla', onPress: () => send('Z') },
      ],
    );
  };

  const connectionLabel = isConnected
    ? 'Baglantiyi Kes'
    : isTransitioning
      ? 'Baglaniyor...'
      : 'Baglan';

  return (
    <ScrollView style={styles.container} contentContainerStyle={styles.content}>
      {/* Baglanti */}
      <View style={styles.card}>
        <Text style={styles.cardLabel}>Cihaz</Text>
        <Text style={styles.deviceText}>
          {client.sourceKind === 'mock' ? 'Sahte ESP32 (simulasyon)' : 'ESP32 Gonyometre'}
        </Text>
        <TouchableOpacity
          style={[styles.connectBtn, isConnected && styles.disconnectBtn, (busy || isTransitioning) && styles.disabledBtn]}
          onPress={handleConnection}
          disabled={busy || isTransitioning}
          accessibilityRole="button"
        >
          <Text style={styles.btnText}>{connectionLabel}</Text>
        </TouchableOpacity>
      </View>

      {/* Seans durumu */}
      <View style={styles.card}>
        <Text style={styles.cardLabel}>Seans Suresi</Text>
        <Text style={styles.timer} accessibilityLabel={`Seans suresi ${formatDuration(sessionElapsedMs)}`}>
          {formatDuration(sessionElapsedMs)}
        </Text>
        <Text style={[styles.statusValue, isStreaming ? styles.activeText : styles.inactiveText]}>
          {!isConnected
            ? 'BAGLI DEGIL'
            : isStreaming
              ? `AKIS AKTIF (${TX_FREQ_HZ} Hz)`
              : 'BEKLEMEDE'}
        </Text>
      </View>

      {/* Komutlar */}
      <TouchableOpacity
        style={[styles.btn, styles.zeroBtn, (!isConnected || busy) && styles.disabledBtn]}
        onPress={handleZeroCalibration}
        disabled={!isConnected || busy}
        accessibilityRole="button"
      >
        <Text style={styles.btnText}>[Z] SIFIR KALIBRASYONU</Text>
        <Text style={styles.btnSub}>Mevcut durusu 0° referansi yap</Text>
      </TouchableOpacity>

      <TouchableOpacity
        style={[styles.btn, styles.startBtn, (!isConnected || isStreaming || busy) && styles.disabledBtn]}
        onPress={() => send('S')}
        disabled={!isConnected || isStreaming || busy}
        accessibilityRole="button"
      >
        <Text style={styles.btnText}>[S] OLCUMU BASLAT</Text>
        <Text style={styles.btnSub}>{TX_FREQ_HZ} Hz telemetri akisini baslat</Text>
      </TouchableOpacity>

      <TouchableOpacity
        style={[styles.btn, styles.pauseBtn, (!isConnected || !isStreaming || busy) && styles.disabledBtn]}
        onPress={() => send('P')}
        disabled={!isConnected || !isStreaming || busy}
        accessibilityRole="button"
      >
        <Text style={styles.btnText}>[P] OLCUMU DURAKLAT</Text>
        <Text style={styles.btnSub}>Paket iletimini dondur</Text>
      </TouchableOpacity>
    </ScrollView>
  );
};

const styles = StyleSheet.create({
  container: {
    flex: 1,
    backgroundColor: '#121212',
  },
  content: {
    paddingBottom: 16,
  },
  card: {
    backgroundColor: '#1E1E1E',
    borderRadius: 8,
    padding: 16,
    marginBottom: 16,
    alignItems: 'center',
    borderWidth: 1,
    borderColor: '#2D2D2D',
  },
  cardLabel: {
    color: '#888888',
    fontSize: 13,
  },
  deviceText: {
    color: '#E0E0E0',
    fontSize: 16,
    fontWeight: '600',
    marginTop: 4,
    marginBottom: 12,
  },
  connectBtn: {
    alignSelf: 'stretch',
    alignItems: 'center',
    borderRadius: 8,
    paddingVertical: 12,
    backgroundColor: '#0077B6',
  },
  disconnectBtn: {
    backgroundColor: '#455A64',
  },
  timer: {
    color: '#FFFFFF',
    fontSize: 44,
    fontWeight: 'bold',
    fontVariant: ['tabular-nums'],
    marginVertical: 4,
  },
  statusValue: {
    fontSize: 14,
    fontWeight: 'bold',
  },
  activeText: {
    color: '#4CAF50',
  },
  inactiveText: {
    color: '#B0BEC5',
  },
  btn: {
    borderRadius: 8,
    padding: 18,
    alignItems: 'center',
    marginBottom: 16,
  },
  zeroBtn: {
    backgroundColor: '#E65100',
  },
  startBtn: {
    backgroundColor: '#2E7D32',
  },
  pauseBtn: {
    backgroundColor: '#C62828',
  },
  disabledBtn: {
    opacity: 0.4,
  },
  btnText: {
    color: '#FFFFFF',
    fontSize: 16,
    fontWeight: 'bold',
  },
  btnSub: {
    color: '#EEEEEE',
    fontSize: 12,
    marginTop: 4,
  },
});
