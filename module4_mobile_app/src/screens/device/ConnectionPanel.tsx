/**
 * @file ConnectionPanel.tsx
 * @brief Data source, Bluetooth permissions, device list and connect button.
 *
 * - Data source: the built-in ESP32 simulator or the real ESP32 over SPP.
 * - Permission and "Bluetooth is off" notices with a way to fix them.
 * - Paired devices plus a discovery scan (with RSSI); the goniometer first.
 * - Tapping a device selects it and connects.
 */

import React, { useCallback, useEffect, useState } from 'react';
import { ActivityIndicator, Linking, Pressable, StyleSheet, View } from 'react-native';

import { Button, Notice, Panel, Segmented } from '../../components/ui/primitives';
import { Text } from '../../components/ui/Text';
import { DEVICE_NAME } from '../../config/protocol';
import { DataSourceKind } from '../../data/DataSource';
import {
  BluetoothDeviceInfo,
  cancelDiscovery,
  discoverDevices,
  isBluetoothEnabled,
  isBluetoothSupported,
  listBondedDevices,
  requestBluetoothEnabled,
} from '../../services/BluetoothService';
import { BluetoothPermissionResult, requestBluetoothPermissions } from '../../services/permissions';
import { useTelemetry } from '../../state/TelemetryContext';
import { palette, radius, space, type } from '../../theme';

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

interface BluetoothState {
  permission: BluetoothPermissionResult;
  /** null when it could not be checked (permission denied). */
  enabled: boolean | null;
  devices: BluetoothDeviceInfo[];
}

/** Permissions -> is Bluetooth on? -> paired devices. */
async function loadBluetoothState(): Promise<BluetoothState> {
  const permission = await requestBluetoothPermissions();
  if (!permission.canConnect) {
    return { permission, enabled: null, devices: [] };
  }
  const enabled = await isBluetoothEnabled();
  const devices = enabled ? await listBondedDevices() : [];
  return { permission, enabled, devices };
}

export const ConnectionPanel: React.FC = () => {
  const {
    sourceKind, selectSource, selectedDevice, selectDevice, connectionState, connect, disconnect,
    isRecording, deviceNotice,
  } = useTelemetry();

  const [bluetoothSupported] = useState(isBluetoothSupported);
  const [permission, setPermission] = useState<BluetoothPermissionResult | null>(null);
  const [bluetoothOn, setBluetoothOn] = useState<boolean | null>(null);
  const [devices, setDevices] = useState<BluetoothDeviceInfo[]>([]);
  const [scanning, setScanning] = useState(false);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const isConnected = connectionState === 'CONNECTED';
  const isTransitioning = connectionState === 'CONNECTING' || connectionState === 'RECONNECTING';
  const isBluetooth = sourceKind === 'bluetooth';

  const run = async (action: () => Promise<void>) => {
    setBusy(true);
    setError(null);
    try {
      await action();
    } catch (e) {
      setError(errorMessage(e));
    } finally {
      setBusy(false);
    }
  };

  const applyBluetoothState = useCallback((state: BluetoothState) => {
    setPermission(state.permission);
    setBluetoothOn(state.enabled);
    setDevices(state.devices);
  }, []);

  useEffect(() => {
    if (!isBluetooth || !bluetoothSupported) {
      return undefined;
    }
    let active = true; // ignore results that arrive after the screen closed
    loadBluetoothState()
      .then((state) => active && applyBluetoothState(state))
      .catch((e) => active && setError(errorMessage(e)));
    return () => {
      active = false;
    };
  }, [isBluetooth, bluetoothSupported, applyBluetoothState]);

  const chooseSource = (kind: DataSourceKind) => run(() => selectSource(kind));

  const turnBluetoothOn = () => run(async () => {
    await requestBluetoothEnabled();
    applyBluetoothState(await loadBluetoothState());
  });

  const scan = async () => {
    setScanning(true);
    setError(null);
    try {
      setDevices(await discoverDevices());
    } catch (e) {
      setError(errorMessage(e));
    } finally {
      setScanning(false);
    }
  };

  const pickDevice = (device: BluetoothDeviceInfo) => run(async () => {
    if (connectionState !== 'DISCONNECTED') {
      await disconnect();
    }
    selectDevice({ name: device.name, address: device.address });
    await connect();
  });

  const toggleConnection = () => run(isConnected || isTransitioning ? disconnect : connect);

  const canConnect = !busy && (!isBluetooth || selectedDevice !== null);
  const deviceLabel = isBluetooth ? selectedDevice?.name ?? 'no device' : 'the simulator';

  const banner = isConnected
    ? { tone: 'ok' as const, text: `Connected to ${deviceLabel}` }
    : connectionState === 'RECONNECTING'
      ? { tone: 'warn' as const, text: 'Connection lost. Reconnecting.' }
      : connectionState === 'CONNECTING'
        ? { tone: 'warn' as const, text: `Connecting to ${deviceLabel}` }
        : { tone: 'bad' as const, text: 'Disconnected' };

  return (
    <Panel title="Connection">
      <Notice tone={banner.tone} text={banner.text} testID="connection-banner" />
      {!isConnected && deviceNotice !== null && <Notice tone={deviceNotice.tone} text={deviceNotice.text} testID="connection-notice" />}
      {isRecording && <Text style={[type.small, styles.recording]}>A recording is running. Disconnecting ends and saves it.</Text>}
      <Segmented<DataSourceKind>
        value={sourceKind}
        onChange={chooseSource}
        disabled={busy || isRecording}
        options={[
          { value: 'mock', label: 'Simulator' },
          { value: 'bluetooth', label: 'Bluetooth', disabled: !bluetoothSupported },
        ]}
      />
      <Text style={[type.small, styles.note]}>
        {sourceKind === 'mock'
          ? 'A built-in ESP32 that squats at 50 Hz and obeys every command, including the device settings below.'
          : `Pair ${DEVICE_NAME} (PIN 1234) in the phone's Bluetooth settings first.`}
      </Text>
      {!bluetoothSupported && (
        <Text style={[type.small, styles.note]}>Bluetooth needs the development build or the APK; the web build runs the simulator only.</Text>
      )}

      {isBluetooth && permission !== null && !permission.canConnect && (
        <Notice tone="warn" text='Bluetooth permission was denied. Allow "Nearby devices" for this app.'
          action={{ label: 'Open settings', onPress: () => Linking.openSettings() }} />
      )}
      {isBluetooth && bluetoothOn === false && (
        <Notice tone="warn" text="Bluetooth is turned off." action={{ label: 'Turn on', onPress: turnBluetoothOn }} />
      )}

      {isBluetooth && permission?.canConnect === true && bluetoothOn === true && (
        <View style={styles.devices}>
          <View style={styles.listHead}>
            <Text style={type.label}>Devices</Text>
            {scanning
              ? <Button label="Stop" kind="quiet" onPress={() => cancelDiscovery().catch(() => {})} />
              : <Button label="Scan" kind="quiet" onPress={scan} disabled={!permission.canScan || busy} />}
          </View>
          {scanning && (
            <View style={styles.scanning}>
              <ActivityIndicator color={palette.accent} />
              <Text style={type.small}>Scanning for nearby devices</Text>
            </View>
          )}
          {devices.length === 0 && !scanning && (
            <Text style={type.small}>{`No devices yet. Pair ${DEVICE_NAME} in the phone's Bluetooth settings, or tap Scan.`}</Text>
          )}
          {devices.map((device) => {
            const selected = selectedDevice?.address === device.address;
            return (
              <Pressable
                key={device.address}
                style={[styles.device, selected && styles.deviceSelected]}
                onPress={() => pickDevice(device)}
                disabled={busy || isRecording}
                accessibilityRole="button"
                accessibilityState={{ selected }}
                accessibilityLabel={`${device.name}, ${device.address}`}
              >
                <View style={styles.deviceInfo}>
                  <Text style={type.body}>{device.name}</Text>
                  <Text style={type.small}>{device.address}</Text>
                </View>
                <View style={styles.tags}>
                  {device.name === DEVICE_NAME && <Text style={[type.small, styles.tagTarget]}>Goniometer</Text>}
                  {device.bonded && <Text style={type.small}>Paired</Text>}
                  {device.rssi !== null && <Text style={type.small}>{`${device.rssi} dBm`}</Text>}
                </View>
              </Pressable>
            );
          })}
        </View>
      )}

      {error !== null && <Text style={[type.body, styles.error]}>{error}</Text>}

      <Button
        testID="connect-button"
        label={isConnected || isTransitioning ? 'Disconnect' : `Connect to ${deviceLabel}`}
        kind={isConnected || isTransitioning ? 'danger' : 'primary'}
        onPress={toggleConnection}
        busy={busy}
        disabled={!canConnect && !isConnected && !isTransitioning}
        style={styles.connect}
      />
    </Panel>
  );
};

const styles = StyleSheet.create({
  recording: {
    marginBottom: space.s,
  },
  note: {
    marginTop: space.s,
  },
  devices: {
    marginTop: space.m,
    gap: space.s,
  },
  listHead: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
  },
  scanning: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.s,
  },
  device: {
    flexDirection: 'row',
    alignItems: 'center',
    padding: space.m,
    borderRadius: radius.control,
    backgroundColor: palette.base,
    borderWidth: 1,
    borderColor: 'transparent',
  },
  deviceSelected: {
    borderColor: palette.accent,
  },
  deviceInfo: {
    flex: 1,
  },
  tags: {
    alignItems: 'flex-end',
    gap: 2,
  },
  tagTarget: {
    color: palette.accent,
  },
  error: {
    color: palette.bad,
    marginTop: space.m,
  },
  connect: {
    marginTop: space.l,
  },
});
