/**
 * @file SettingsScreen.tsx
 * @brief App preferences, storage management and project information.
 *
 * - Auto-connect to the last Bluetooth device on launch; forget that device
 * - Angle unit for numeric read-outs (degrees / radians)
 * - Saved sessions: count, disk usage, delete all
 * - About: version, protocol, pose model and project details
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import Constants from 'expo-constants';
import React, { useEffect, useState } from 'react';
import { Alert, ScrollView, StyleSheet, Text } from 'react-native';

import { Button, Notice, Panel, Row, Segmented, ToggleRow } from '../components/ui/primitives';
import { TASKS_VISION_VERSION } from '../config/pose';
import {
  DEG_PER_COUNT,
  DEVICE_NAME,
  ENCODER_PPR,
  PACKET_SIZE,
  QUADRATURE_MULTIPLIER,
} from '../config/protocol';
import { AngleUnit } from '../settings/settings';
import { useTelemetry } from '../state/TelemetryContext';
import { StorageInfo } from '../storage/SessionStore';
import { space, type } from '../theme';
import { formatBytes } from '../utils/format';

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

export const SettingsScreen: React.FC = () => {
  const {
    settings, updateSettings, selectDevice, sessionStore, historyVersion, notifyHistoryChanged,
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
          text: 'Delete all',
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
  const noSessions = storage === null || storage.sessionCount === 0;

  return (
    <ScrollView contentContainerStyle={styles.content}>
      <Panel title="Connection">
        <ToggleRow
          label="Connect on launch"
          hint="Connects to the last Bluetooth device when the app starts."
          value={settings.autoConnect}
          onChange={(autoConnect) => updateSettings({ autoConnect })}
        />
        <Row label="Last device" value={lastDevice === null ? 'None' : lastDevice.name} />
        {lastDevice !== null && <Text style={type.small}>{lastDevice.address}</Text>}
        {lastDevice !== null && (
          <Button label="Forget device" kind="secondary" onPress={forgetDevice} style={styles.gapTop} />
        )}
      </Panel>

      <Panel title="Display">
        <Text style={[type.label, styles.gapBottom]}>Angle unit</Text>
        <Segmented<AngleUnit>
          testID="angle-unit"
          value={settings.angleUnit}
          onChange={(angleUnit) => updateSettings({ angleUnit })}
          options={[{ value: 'deg', label: 'Degrees (°)' }, { value: 'rad', label: 'Radians' }]}
        />
        <Text style={[type.small, styles.gapTop]}>
          Applies to the numeric read-outs. Charts, the simulations and CSV files always use degrees.
        </Text>
      </Panel>

      <Panel title="Storage">
        <Text style={type.body} testID="storage-summary">
          {storage === null
            ? 'Counting saved sessions'
            : `${storage.sessionCount} saved session${storage.sessionCount === 1 ? '' : 's'}, ${formatBytes(storage.bytes)}`}
        </Text>
        <Button label="Delete all sessions" kind="danger" onPress={confirmDeleteAll} disabled={noSessions}
          style={styles.gapTop} testID="delete-all" />
        {error !== null && <Notice tone="bad" text={error} />}
      </Panel>

      <Panel title="About">
        <Row label="App version" value={version} />
        <Row label="Device name" value={DEVICE_NAME} />
        <Row label="Link" value="Bluetooth Classic SPP" />
        <Row label="Packet" value={`${PACKET_SIZE} bytes, CRC-16`} />
        <Row label="Encoder" value={`${ENCODER_PPR} PPR × ${QUADRATURE_MULTIPLIER}, ${DEG_PER_COUNT.toFixed(3)}°/count`} />
        <Row label="Pose model" value={`MediaPipe Pose ${TASKS_VISION_VERSION}`} />
        <Row label="Project" value="CSE 396, group 11, module 4" />
        <Row label="University" value="Gebze Technical University" />
        <Row label="Advisor" value="Prof. Dr. Erkan Zergeroğlu" />
      </Panel>
    </ScrollView>
  );
};

const styles = StyleSheet.create({
  content: {
    padding: space.l,
    paddingBottom: space.xxl,
  },
  gapTop: {
    marginTop: space.s,
  },
  gapBottom: {
    marginBottom: space.s,
  },
});
