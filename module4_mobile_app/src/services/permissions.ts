/**
 * @file permissions.ts
 * @brief Android runtime permissions for Bluetooth Classic.
 *
 * Android 12+ (API 31): BLUETOOTH_CONNECT (paired devices, connecting) and
 * BLUETOOTH_SCAN (discovery). Location is also requested because discovery
 * results can be location-filtered unless the app opts out in the manifest.
 * Android 11 and older: ACCESS_FINE_LOCATION covers discovery; connecting
 * needs no runtime permission.
 */

import { Permission, PermissionsAndroid, Platform } from 'react-native';

export interface BluetoothPermissionResult {
  /** Paired devices can be listed and connected to. */
  canConnect: boolean;
  /** Discovery of new (unpaired) devices is allowed. */
  canScan: boolean;
}

const ANDROID_12_API = 31;

export async function requestBluetoothPermissions(): Promise<BluetoothPermissionResult> {
  if (Platform.OS !== 'android') {
    return { canConnect: true, canScan: true };
  }

  const P = PermissionsAndroid.PERMISSIONS;
  const granted = (result: Record<string, string>, permission: Permission) =>
    result[permission] === PermissionsAndroid.RESULTS.GRANTED;

  if (Number(Platform.Version) >= ANDROID_12_API) {
    const wanted = [P.BLUETOOTH_CONNECT, P.BLUETOOTH_SCAN, P.ACCESS_FINE_LOCATION];
    const result = await PermissionsAndroid.requestMultiple(wanted);
    return {
      canConnect: granted(result, P.BLUETOOTH_CONNECT),
      canScan: granted(result, P.BLUETOOTH_SCAN),
    };
  }

  const result = await PermissionsAndroid.requestMultiple([P.ACCESS_FINE_LOCATION]);
  return { canConnect: true, canScan: granted(result, P.ACCESS_FINE_LOCATION) };
}
