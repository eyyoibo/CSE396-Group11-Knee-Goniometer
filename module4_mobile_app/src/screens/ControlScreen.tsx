/**
 * @file ControlScreen.tsx
 * @brief Connection, remote Z/S/P commands and session timer screen
 *
 * - Connect / Disconnect
 * - [Z] Zero calibration: asks for confirmation to prevent accidental presses.
 * - [S] Start streaming, [P] pause streaming.
 * - Session timer: runs while streaming, stops on P, resumes on S.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut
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

  /** Runs the action and shows any error to the user. */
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

  const send = (command: Command) => run(`Command failed (${command})`, () => sendCommand(command));

  const handleConnection = () => {
    if (isConnected) {
      run('Disconnect failed', disconnect);
    } else {
      run('Connection failed', connect);
    }
  };

  const handleZeroCalibration = () => {
    Alert.alert(
      'Zero Calibration (Z)',
      'Are the participant\'s legs fully extended? The current encoder position will be set as the 0 degree reference.',
      [
        { text: 'Cancel', style: 'cancel' },
        { text: 'Set Zero', onPress: () => send('Z') },
      ],
    );
  };

  const connectionLabel = isConnected
    ? 'Disconnect'
    : isTransitioning
      ? 'Connecting...'
      : 'Connect';

  return (
    <ScrollView style={styles.container} contentContainerStyle={styles.content}>
      {/* Connection */}
      <View style={styles.card}>
        <Text style={styles.cardLabel}>Device</Text>
        <Text style={styles.deviceText}>
          {client.sourceKind === 'mock' ? 'Mock ESP32 (simulation)' : 'ESP32 Goniometer'}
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

      {/* Session status */}
      <View style={styles.card}>
        <Text style={styles.cardLabel}>Session Time</Text>
        <Text style={styles.timer} accessibilityLabel={`Session time ${formatDuration(sessionElapsedMs)}`}>
          {formatDuration(sessionElapsedMs)}
        </Text>
        <Text style={[styles.statusValue, isStreaming ? styles.activeText : styles.inactiveText]}>
          {!isConnected
            ? 'NOT CONNECTED'
            : isStreaming
              ? `STREAMING (${TX_FREQ_HZ} Hz)`
              : 'IDLE'}
        </Text>
      </View>

      {/* Commands */}
      <TouchableOpacity
        style={[styles.btn, styles.zeroBtn, (!isConnected || busy) && styles.disabledBtn]}
        onPress={handleZeroCalibration}
        disabled={!isConnected || busy}
        accessibilityRole="button"
      >
        <Text style={styles.btnText}>[Z] ZERO CALIBRATION</Text>
        <Text style={styles.btnSub}>Set the current posture as 0°</Text>
      </TouchableOpacity>

      <TouchableOpacity
        style={[styles.btn, styles.startBtn, (!isConnected || isStreaming || busy) && styles.disabledBtn]}
        onPress={() => send('S')}
        disabled={!isConnected || isStreaming || busy}
        accessibilityRole="button"
      >
        <Text style={styles.btnText}>[S] START MEASUREMENT</Text>
        <Text style={styles.btnSub}>Start the {TX_FREQ_HZ} Hz telemetry stream</Text>
      </TouchableOpacity>

      <TouchableOpacity
        style={[styles.btn, styles.pauseBtn, (!isConnected || !isStreaming || busy) && styles.disabledBtn]}
        onPress={() => send('P')}
        disabled={!isConnected || !isStreaming || busy}
        accessibilityRole="button"
      >
        <Text style={styles.btnText}>[P] PAUSE MEASUREMENT</Text>
        <Text style={styles.btnSub}>Pause packet transmission</Text>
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
