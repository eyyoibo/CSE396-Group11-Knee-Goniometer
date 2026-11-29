/**
 * @file SettingsScreen.tsx
 * @brief App preferences, storage management and project information
 *
 * - Auto-connect to the last Bluetooth device on launch; forget that device
 * - Angle unit for numeric read-outs (degrees / radians)
 * - Saved sessions: count, disk usage, delete all
 * - About: version, protocol and project details
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import Constants from 'expo-constants';
import React, { useEffect, useState } from 'react';
import {
  Alert,
  ScrollView,
  StyleSheet,
  Switch,
  Text,
  TouchableOpacity,
  View,
} from 'react-native';

import {
  DEG_PER_COUNT,
  DEVICE_NAME,
  ENCODER_PPR,
  PACKET_SIZE,
  QUADRATURE_MULTIPLIER,
  TX_FREQ_HZ,
} from '../config/protocol';
import { AngleUnit } from '../settings/settings';
import { useTelemetry } from '../state/TelemetryContext';
import { StorageInfo } from '../storage/SessionStore';
import { formatBytes } from '../utils/format';

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

const UNITS: { key: AngleUnit; label: string }[] = [
  { key: 'deg', label: 'Degrees (°)' },
  { key: 'rad', label: 'Radians (rad)' },
];

const InfoRow: React.FC<{ label: string; value: string }> = ({ label, value }) => (
  <View style={styles.infoRow}>
    <Text style={styles.infoLabel}>{label}</Text>
    <Text style={styles.infoValue}>{value}</Text>
  </View>
);

export const SettingsScreen: React.FC = () => {
  const {
    settings,
    updateSettings,
    selectDevice,
    sessionStore,
    historyVersion,
    notifyHistoryChanged,
  } = useTelemetry();
  const [storage, setStorage] = useState<StorageInfo | null>(null);
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    let active = true;
    sessionStore
      .storageInfo()
      .then((info) => active && setStorage(info))
      .catch((e) => active && setError(errorMessage(e)));
    return () => {
      active = false;
    };
  }, [sessionStore, historyVersion]);

  const forgetDevice = () => {
    selectDevice(null);
    updateSettings({ autoConnect: false });
  };

  const confirmDeleteAll = () => {
    Alert.alert(
      'Delete all sessions?',
      'Every saved session and its CSV file will be removed from this phone. This cannot be undone.',
      [
        { text: 'Cancel', style: 'cancel' },
        {
          text: 'Delete All',
          style: 'destructive',
          onPress: async () => {
            try {
              await sessionStore.clear();
              notifyHistoryChanged();
            } catch (e) {
              setError(errorMessage(e));
            }
          },
        },
      ],
    );
  };

  const { lastDevice } = settings;
  const version = Constants.expoConfig?.version ?? '1.0.0';

  return (
    <ScrollView style={styles.container} contentContainerStyle={styles.content}>
      {/* Connection */}
      <Text style={styles.sectionTitle}>Connection</Text>
      <View style={styles.card}>
        <View style={styles.switchRow}>
          <View style={styles.switchText}>
            <Text style={styles.label}>Auto-connect on launch</Text>
            <Text style={styles.hint}>Connects to the last Bluetooth device when the app starts.</Text>
          </View>
          <Switch
            value={settings.autoConnect}
            onValueChange={(value) => updateSettings({ autoConnect: value })}
            accessibilityLabel="Auto-connect on launch"
            trackColor={{ true: '#0077B6', false: '#455A64' }}
          />
        </View>
        <View style={styles.divider} />
        <Text style={styles.label}>Last device</Text>
        <Text style={styles.hint}>
          {lastDevice === null ? 'None. Choose one on the Connect tab.' : `${lastDevice.name} (${lastDevice.address})`}
        </Text>
        {lastDevice !== null && (
          <TouchableOpacity style={styles.smallButton} onPress={forgetDevice} accessibilityRole="button">
            <Text style={styles.smallButtonText}>Forget Device</Text>
          </TouchableOpacity>
        )}
      </View>

      {/* Display */}
      <Text style={styles.sectionTitle}>Display</Text>
      <View style={styles.card}>
        <Text style={styles.label}>Angle unit</Text>
        <View style={styles.segment}>
          {UNITS.map(({ key, label }) => {
            const active = settings.angleUnit === key;
            return (
              <TouchableOpacity
                key={key}
                style={[styles.segmentItem, active && styles.segmentActive]}
                onPress={() => updateSettings({ angleUnit: key })}
                accessibilityRole="button"
                accessibilityState={{ selected: active }}
              >
                <Text style={[styles.segmentText, active && styles.segmentTextActive]}>{label}</Text>
              </TouchableOpacity>
            );
          })}
        </View>
        <Text style={styles.hint}>
          Applies to the numeric read-outs. The gauge scale, charts and CSV files always use degrees.
        </Text>
      </View>

      {/* Storage */}
      <Text style={styles.sectionTitle}>Storage</Text>
      <View style={styles.card}>
        <Text style={styles.label}>
          {storage === null
            ? 'Calculating...'
            : `${storage.sessionCount} saved session${storage.sessionCount === 1 ? '' : 's'}  ·  ${formatBytes(storage.bytes)}`}
        </Text>
        <TouchableOpacity
          style={[styles.dangerButton, (storage === null || storage.sessionCount === 0) && styles.disabled]}
          onPress={confirmDeleteAll}
          disabled={storage === null || storage.sessionCount === 0}
          accessibilityRole="button"
        >
          <Text style={styles.dangerText}>Delete All Sessions</Text>
        </TouchableOpacity>
        {error !== null && <Text style={styles.error}>{error}</Text>}
      </View>

      {/* About */}
      <Text style={styles.sectionTitle}>About</Text>
      <View style={styles.card}>
        <InfoRow label="App version" value={version} />
        <InfoRow label="Device name" value={DEVICE_NAME} />
        <InfoRow label="Link" value="Bluetooth Classic SPP" />
        <InfoRow label="Packet" value={`${PACKET_SIZE} bytes, CRC-16, ${TX_FREQ_HZ} Hz`} />
        <InfoRow
          label="Encoder"
          value={`${ENCODER_PPR} PPR × ${QUADRATURE_MULTIPLIER} = ${DEG_PER_COUNT.toFixed(3)}°/count`}
        />
        <InfoRow label="Project" value="CSE 396 · Group 11 · Module 4" />
        <InfoRow label="University" value="Gebze Technical University" />
        <InfoRow label="Advisor" value="Prof. Dr. Erkan Zergeroğlu" />
      </View>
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
  sectionTitle: {
    color: '#B0BEC5',
    fontSize: 13,
    fontWeight: '600',
    marginBottom: 8,
    marginTop: 4,
  },
  card: {
    backgroundColor: '#1E1E1E',
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#2D2D2D',
    padding: 12,
    marginBottom: 16,
  },
  switchRow: {
    flexDirection: 'row',
    alignItems: 'center',
  },
  switchText: {
    flex: 1,
    marginRight: 12,
  },
  label: {
    color: '#FFFFFF',
    fontSize: 15,
    fontWeight: '600',
  },
  hint: {
    color: '#888888',
    fontSize: 12,
    marginTop: 4,
  },
  divider: {
    height: StyleSheet.hairlineWidth,
    backgroundColor: '#2D2D2D',
    marginVertical: 12,
  },
  smallButton: {
    alignSelf: 'flex-start',
    marginTop: 10,
    paddingHorizontal: 12,
    paddingVertical: 6,
    borderRadius: 6,
    borderWidth: 1,
    borderColor: '#00B4D8',
  },
  smallButtonText: {
    color: '#00B4D8',
    fontSize: 13,
    fontWeight: '600',
  },
  segment: {
    flexDirection: 'row',
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#2D2D2D',
    overflow: 'hidden',
    marginTop: 8,
  },
  segmentItem: {
    flex: 1,
    paddingVertical: 10,
    alignItems: 'center',
    backgroundColor: '#121212',
  },
  segmentActive: {
    backgroundColor: '#0077B6',
  },
  segmentText: {
    color: '#B0BEC5',
    fontWeight: '600',
  },
  segmentTextActive: {
    color: '#FFFFFF',
  },
  dangerButton: {
    marginTop: 12,
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#C62828',
    paddingVertical: 10,
    alignItems: 'center',
  },
  dangerText: {
    color: '#EF9A9A',
    fontSize: 15,
    fontWeight: '600',
  },
  disabled: {
    opacity: 0.4,
  },
  error: {
    color: '#EF9A9A',
    fontSize: 13,
    marginTop: 8,
  },
  infoRow: {
    flexDirection: 'row',
    justifyContent: 'space-between',
    paddingVertical: 5,
  },
  infoLabel: {
    color: '#888888',
    fontSize: 13,
  },
  infoValue: {
    color: '#E0E0E0',
    fontSize: 13,
    flexShrink: 1,
    textAlign: 'right',
    marginLeft: 12,
  },
});
