/**
 * @file ControlScreen.tsx
 * @brief Connection, remote Z/S/P commands and session timer screen
 *
 * - Connect / Disconnect
 * - [Z] Zero calibration: must be held for 1 second to prevent accidental presses.
 * - [S] Start streaming, [P] pause streaming.
 * - Session timer: runs while streaming, stops on P, resumes on S.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useState } from 'react';
import { Alert, ScrollView, StyleSheet, Text, TouchableOpacity, View } from 'react-native';

import { HoldButton } from '../components/HoldButton';
import { displayedFlexion } from '../components/legGeometry';
import { Command, TX_FREQ_HZ } from '../config/protocol';
import { HOLD_TO_ZERO_MS } from '../config/ui';
import { useTelemetry } from '../state/TelemetryContext';
import { formatAngle, formatDuration } from '../utils/format';

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

export const ControlScreen: React.FC = () => {
  const {
    sourceKind,
    selectedDevice,
    connectionState,
    isStreaming,
    sessionElapsedMs,
    connect,
    disconnect,
    sendCommand,
    isRecording,
    recordedSamples,
    endSession,
    saveError,
    metrics,
    settings,
  } = useTelemetry();
  const [busy, setBusy] = useState(false);

  const isConnected = connectionState === 'CONNECTED';
  const isTransitioning = connectionState === 'CONNECTING'
    || connectionState === 'SCANNING'
    || connectionState === 'RECONNECTING';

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

  const handleEndSession = () => run('Could not save session', async () => {
    const saved = await endSession();
    Alert.alert(
      saved === null ? 'Nothing to save' : 'Session saved',
      saved === null
        ? 'No data was recorded in this session.'
        : `${saved.fileName}
${saved.sampleCount} samples. See the History tab.`,
    );
  });

  const send = (command: Command) => run(`Command failed (${command})`, () => sendCommand(command));

  const handleConnection = () => {
    if (isConnected) {
      run('Disconnect failed', disconnect);
    } else {
      run('Connection failed', connect);
    }
  };

  /** Bluetooth needs a device chosen on the Connect tab first. */
  const needsDevice = sourceKind === 'bluetooth' && selectedDevice === null && !isConnected;
  const connectDisabled = busy || isTransitioning || needsDevice;

  const shown = (value: number) => (Number.isFinite(value) ? displayedFlexion(value) : value);
  const leftText = formatAngle(shown(metrics.leftAngle), settings.angleUnit);
  const rightText = formatAngle(shown(metrics.rightAngle), settings.angleUnit);

  const connectionLabel = isConnected
    ? 'Disconnect'
    : connectionState === 'RECONNECTING'
      ? 'Reconnecting...'
      : isTransitioning
        ? 'Connecting...'
        : 'Connect';

  return (
    <ScrollView style={styles.container} contentContainerStyle={styles.content}>
      {/* Connection */}
      <View style={styles.card}>
        <Text style={styles.cardLabel}>Device</Text>
        <Text style={styles.deviceText}>
          {sourceKind === 'mock'
            ? 'Mock ESP32 (simulation)'
            : selectedDevice?.name ?? 'No device selected'}
        </Text>
        {sourceKind === 'bluetooth' && selectedDevice === null && (
          <Text style={styles.cardLabel}>Choose a device on the Connect tab.</Text>
        )}
        <TouchableOpacity
          style={[styles.connectBtn, isConnected && styles.disconnectBtn, connectDisabled && styles.disabledBtn]}
          onPress={handleConnection}
          disabled={connectDisabled}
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
        {isRecording && (
          <Text style={styles.recording} accessibilityLabel={`Recording, ${recordedSamples} samples`}>
            {`● REC  ${recordedSamples} samples`}
          </Text>
        )}
        {saveError !== null && <Text style={styles.saveError}>{`Could not save session: ${saveError}`}</Text>}
        <View style={styles.angleRow}>
          <View style={styles.angleCol}>
            <Text style={styles.cardLabel}>Left</Text>
            <Text style={styles.angleValue} accessibilityLabel={`Left knee ${leftText}`}>{leftText}</Text>
          </View>
          <View style={styles.angleCol}>
            <Text style={styles.cardLabel}>Right</Text>
            <Text style={styles.angleValue} accessibilityLabel={`Right knee ${rightText}`}>{rightText}</Text>
          </View>
        </View>
      </View>

      {/* Commands */}
      <HoldButton
        style={[styles.btn, styles.zeroBtn, (!isConnected || busy) && styles.disabledBtn]}
        onHoldComplete={() => send('Z')}
        holdMs={HOLD_TO_ZERO_MS}
        disabled={!isConnected || busy}
        accessibilityLabel="Zero calibration"
      >
        <Text style={styles.btnText}>[Z] ZERO CALIBRATION</Text>
        <Text style={styles.btnSub}>
          Hold {HOLD_TO_ZERO_MS / 1000} s with legs fully extended to set 0°
        </Text>
      </HoldButton>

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

      <TouchableOpacity
        style={[styles.btn, styles.endBtn, (!isRecording || busy) && styles.disabledBtn]}
        onPress={handleEndSession}
        disabled={!isRecording || busy}
        accessibilityRole="button"
      >
        <Text style={styles.btnText}>END &amp; SAVE SESSION</Text>
        <Text style={styles.btnSub}>Stop recording and save it to History</Text>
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
  recording: {
    color: '#EF5350',
    fontSize: 13,
    fontWeight: 'bold',
    marginTop: 6,
    fontVariant: ['tabular-nums'],
  },
  saveError: {
    color: '#EF9A9A',
    fontSize: 12,
    marginTop: 6,
    textAlign: 'center',
  },
  endBtn: {
    borderWidth: 1,
    borderColor: '#B0BEC5',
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
  angleRow: {
    flexDirection: 'row',
    alignSelf: 'stretch',
    marginTop: 14,
  },
  angleCol: {
    flex: 1,
    alignItems: 'center',
  },
  angleValue: {
    color: '#00B4D8',
    fontSize: 28,
    fontWeight: 'bold',
    fontVariant: ['tabular-nums'],
    marginTop: 2,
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
