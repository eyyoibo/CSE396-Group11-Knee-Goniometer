/**
 * @file ConnectionScreen.tsx
 * @brief Data source selection, Bluetooth device discovery and connection
 *
 * - Status banner (red: disconnected, yellow: connecting, green: connected)
 * - Data source: built-in simulation or the real ESP32 over Bluetooth SPP
 * - Permission and "Bluetooth is off" warnings
 * - Paired devices plus a discovery scan (with RSSI); the goniometer is listed first
 * - Tapping a device selects it and connects
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useCallback, useEffect, useState } from 'react';
import {
  ActivityIndicator,
  Linking,
  ScrollView,
  StyleSheet,
  Text,
  TouchableOpacity,
  View,
} from 'react-native';

import { DEVICE_NAME } from '../config/protocol';
import { DataSourceKind } from '../data/DataSource';
import {
  BluetoothDeviceInfo,
  cancelDiscovery,
  discoverDevices,
  isBluetoothEnabled,
  isBluetoothSupported,
  listBondedDevices,
  requestBluetoothEnabled,
} from '../services/BluetoothService';
import { BluetoothPermissionResult, requestBluetoothPermissions } from '../services/permissions';
import { useTelemetry } from '../state/TelemetryContext';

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

export const ConnectionScreen: React.FC = () => {
  const {
    sourceKind,
    selectSource,
    selectedDevice,
    selectDevice,
    connectionState,
    connect,
    disconnect,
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

  /** Runs an action, shows its error inline and blocks other actions meanwhile. */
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

  const stopScan = () => {
    cancelDiscovery().catch(() => {});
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
  const deviceLabel = isBluetooth ? selectedDevice?.name ?? 'no device' : 'simulation';

  const banner = isConnected
    ? { style: styles.bannerOk, text: `Connected to ${deviceLabel}` }
    : connectionState === 'RECONNECTING'
      ? { style: styles.bannerPending, text: 'Connection lost. Reconnecting...' }
      : connectionState === 'CONNECTING'
        ? { style: styles.bannerPending, text: `Connecting to ${deviceLabel}...` }
        : { style: styles.bannerOff, text: 'Disconnected' };

  return (
    <ScrollView style={styles.container} contentContainerStyle={styles.content}>
      {/* Status banner */}
      <View style={[styles.banner, banner.style]} accessibilityRole="header">
        <Text style={styles.bannerText}>{banner.text}</Text>
      </View>

      {/* Data source */}
      <Text style={styles.sectionTitle}>Data source</Text>
      <View style={styles.segment}>
        {(['mock', 'bluetooth'] as const).map((kind) => {
          const disabled = busy || (kind === 'bluetooth' && !bluetoothSupported);
          const active = sourceKind === kind;
          return (
            <TouchableOpacity
              key={kind}
              style={[styles.segmentItem, active && styles.segmentActive, disabled && styles.disabled]}
              onPress={() => chooseSource(kind)}
              disabled={disabled}
              accessibilityRole="button"
              accessibilityState={{ selected: active, disabled }}
            >
              <Text style={[styles.segmentText, active && styles.segmentTextActive]}>
                {kind === 'mock' ? 'Simulation' : 'Bluetooth'}
              </Text>
            </TouchableOpacity>
          );
        })}
      </View>
      {!bluetoothSupported && (
        <Text style={styles.note}>
          Bluetooth needs the development build (npx expo run:android).
          Expo Go supports the simulation only.
        </Text>
      )}

      {isBluetooth && permission !== null && !permission.canConnect && (
        <View style={styles.warning}>
          <Text style={styles.warningText}>
            Bluetooth permission was denied. Allow &quot;Nearby devices&quot; for this app to
            list and connect to the goniometer.
          </Text>
          <TouchableOpacity style={styles.smallButton} onPress={() => Linking.openSettings()}>
            <Text style={styles.smallButtonText}>Open Settings</Text>
          </TouchableOpacity>
        </View>
      )}

      {isBluetooth && bluetoothOn === false && (
        <View style={styles.warning}>
          <Text style={styles.warningText}>Bluetooth is turned off.</Text>
          <TouchableOpacity style={styles.smallButton} onPress={turnBluetoothOn} disabled={busy}>
            <Text style={styles.smallButtonText}>Turn On</Text>
          </TouchableOpacity>
        </View>
      )}

      {/* Devices */}
      {isBluetooth && permission?.canConnect && bluetoothOn && (
        <>
          <View style={styles.listHeader}>
            <Text style={styles.sectionTitle}>Devices</Text>
            {scanning ? (
              <TouchableOpacity style={styles.smallButton} onPress={stopScan}>
                <Text style={styles.smallButtonText}>Stop</Text>
              </TouchableOpacity>
            ) : (
              <TouchableOpacity
                style={[styles.smallButton, (!permission.canScan || busy) && styles.disabled]}
                onPress={scan}
                disabled={!permission.canScan || busy}
              >
                <Text style={styles.smallButtonText}>Scan</Text>
              </TouchableOpacity>
            )}
          </View>

          {scanning && (
            <View style={styles.scanningRow}>
              <ActivityIndicator color="#00B4D8" />
              <Text style={styles.note}>Scanning for nearby devices...</Text>
            </View>
          )}

          {devices.length === 0 && !scanning && (
            <Text style={styles.note}>
              No devices yet. Pair {DEVICE_NAME} in Android Bluetooth settings, or tap Scan.
            </Text>
          )}

          {devices.map((device) => {
            const selected = selectedDevice?.address === device.address;
            return (
              <TouchableOpacity
                key={device.address}
                style={[styles.deviceRow, selected && styles.deviceSelected]}
                onPress={() => pickDevice(device)}
                disabled={busy}
                accessibilityRole="button"
                accessibilityState={{ selected }}
                accessibilityLabel={`${device.name}, ${device.address}`}
              >
                <View style={styles.deviceInfo}>
                  <Text style={styles.deviceName}>{device.name}</Text>
                  <Text style={styles.deviceAddress}>{device.address}</Text>
                </View>
                <View style={styles.deviceTags}>
                  {device.name === DEVICE_NAME && <Text style={styles.tagTarget}>Goniometer</Text>}
                  {device.bonded && <Text style={styles.tag}>Paired</Text>}
                  {device.rssi !== null && <Text style={styles.rssi}>{`${device.rssi} dBm`}</Text>}
                </View>
              </TouchableOpacity>
            );
          })}
        </>
      )}

      {error !== null && <Text style={styles.error}>{error}</Text>}

      {/* Main connect button */}
      <TouchableOpacity
        style={[
          styles.connectButton,
          (isConnected || isTransitioning) && styles.disconnectButton,
          !canConnect && !isConnected && styles.disabled,
        ]}
        onPress={toggleConnection}
        disabled={busy || (!canConnect && !isConnected && !isTransitioning)}
        accessibilityRole="button"
      >
        <Text style={styles.connectText}>
          {isConnected || isTransitioning ? 'Disconnect' : `Connect (${deviceLabel})`}
        </Text>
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
  banner: {
    borderRadius: 8,
    padding: 12,
    marginBottom: 16,
  },
  bannerOk: {
    backgroundColor: '#2E7D32',
  },
  bannerPending: {
    backgroundColor: '#F9A825',
  },
  bannerOff: {
    backgroundColor: '#C62828',
  },
  bannerText: {
    color: '#FFFFFF',
    fontSize: 15,
    fontWeight: 'bold',
    textAlign: 'center',
  },
  sectionTitle: {
    color: '#B0BEC5',
    fontSize: 13,
    fontWeight: '600',
    marginBottom: 8,
  },
  segment: {
    flexDirection: 'row',
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#2D2D2D',
    overflow: 'hidden',
    marginBottom: 8,
  },
  segmentItem: {
    flex: 1,
    paddingVertical: 10,
    alignItems: 'center',
    backgroundColor: '#1E1E1E',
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
  note: {
    color: '#888888',
    fontSize: 12,
    marginBottom: 12,
  },
  warning: {
    backgroundColor: '#3E2723',
    borderRadius: 8,
    padding: 12,
    marginBottom: 12,
  },
  warningText: {
    color: '#FFCC80',
    fontSize: 13,
    marginBottom: 8,
  },
  listHeader: {
    flexDirection: 'row',
    justifyContent: 'space-between',
    alignItems: 'center',
    marginTop: 8,
  },
  scanningRow: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 8,
  },
  smallButton: {
    alignSelf: 'flex-start',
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
  deviceRow: {
    flexDirection: 'row',
    alignItems: 'center',
    backgroundColor: '#1E1E1E',
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#2D2D2D',
    padding: 12,
    marginBottom: 8,
  },
  deviceSelected: {
    borderColor: '#00B4D8',
  },
  deviceInfo: {
    flex: 1,
  },
  deviceName: {
    color: '#FFFFFF',
    fontSize: 15,
    fontWeight: '600',
  },
  deviceAddress: {
    color: '#757575',
    fontSize: 12,
    marginTop: 2,
  },
  deviceTags: {
    alignItems: 'flex-end',
    gap: 4,
  },
  tag: {
    color: '#B0BEC5',
    fontSize: 11,
  },
  tagTarget: {
    color: '#4CAF50',
    fontSize: 11,
    fontWeight: 'bold',
  },
  rssi: {
    color: '#00B4D8',
    fontSize: 11,
  },
  error: {
    color: '#EF9A9A',
    fontSize: 13,
    marginVertical: 8,
  },
  connectButton: {
    marginTop: 8,
    borderRadius: 8,
    paddingVertical: 14,
    alignItems: 'center',
    backgroundColor: '#0077B6',
  },
  disconnectButton: {
    backgroundColor: '#455A64',
  },
  connectText: {
    color: '#FFFFFF',
    fontSize: 16,
    fontWeight: 'bold',
  },
  disabled: {
    opacity: 0.4,
  },
});
