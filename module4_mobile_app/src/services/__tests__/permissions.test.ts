/**
 * @file permissions.test.ts
 * @brief Bluetooth runtime permission requests per Android version.
 */

import { PermissionsAndroid, Platform } from 'react-native';

import { requestBluetoothPermissions } from '../permissions';

const P = PermissionsAndroid.PERMISSIONS;
const { GRANTED, DENIED } = PermissionsAndroid.RESULTS;

function setPlatform(os: string, version: number) {
  Object.defineProperty(Platform, 'OS', { value: os, configurable: true });
  Object.defineProperty(Platform, 'Version', { value: version, configurable: true });
}

const originalOS = Platform.OS;
const originalVersion = Platform.Version;

afterEach(() => {
  setPlatform(originalOS, originalVersion as number);
  jest.restoreAllMocks();
});

describe('requestBluetoothPermissions', () => {
  it('asks for CONNECT, SCAN and location on Android 12+', async () => {
    setPlatform('android', 34);
    const request = jest.spyOn(PermissionsAndroid, 'requestMultiple').mockResolvedValue({
      [P.BLUETOOTH_CONNECT]: GRANTED,
      [P.BLUETOOTH_SCAN]: GRANTED,
      [P.ACCESS_FINE_LOCATION]: DENIED,
    } as never);

    await expect(requestBluetoothPermissions()).resolves.toEqual({ canConnect: true, canScan: true });
    expect(request).toHaveBeenCalledWith([P.BLUETOOTH_CONNECT, P.BLUETOOTH_SCAN, P.ACCESS_FINE_LOCATION]);
  });

  it('cannot connect on Android 12+ when CONNECT is denied', async () => {
    setPlatform('android', 31);
    jest.spyOn(PermissionsAndroid, 'requestMultiple').mockResolvedValue({
      [P.BLUETOOTH_CONNECT]: DENIED,
      [P.BLUETOOTH_SCAN]: DENIED,
      [P.ACCESS_FINE_LOCATION]: DENIED,
    } as never);
    await expect(requestBluetoothPermissions()).resolves.toEqual({ canConnect: false, canScan: false });
  });

  it('only needs location for scanning on Android 11 and older', async () => {
    setPlatform('android', 30);
    const request = jest.spyOn(PermissionsAndroid, 'requestMultiple').mockResolvedValue({
      [P.ACCESS_FINE_LOCATION]: DENIED,
    } as never);
    await expect(requestBluetoothPermissions()).resolves.toEqual({ canConnect: true, canScan: false });
    expect(request).toHaveBeenCalledWith([P.ACCESS_FINE_LOCATION]);
  });

  it('needs no runtime permissions outside Android', async () => {
    setPlatform('ios', 17);
    const request = jest.spyOn(PermissionsAndroid, 'requestMultiple');
    await expect(requestBluetoothPermissions()).resolves.toEqual({ canConnect: true, canScan: true });
    expect(request).not.toHaveBeenCalled();
  });
});
