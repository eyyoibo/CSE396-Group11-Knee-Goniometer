/**
 * @file withLegacyLocationPermission.test.js
 * @brief Location permission is declared only for Android 11 and older.
 */

const { LOCATION_PERMISSION, setLegacyLocationPermission } = require('../withLegacyLocationPermission');

const permission = (name, extra = {}) => ({ $: { 'android:name': name, ...extra } });

const locationEntries = (androidManifest) => androidManifest.manifest['uses-permission']
  .filter((p) => p.$['android:name'] === LOCATION_PERMISSION);

describe('setLegacyLocationPermission', () => {
  it('adds the permission with maxSdkVersion 30 when it is missing', () => {
    const out = setLegacyLocationPermission({ manifest: { $: {} } });
    expect(locationEntries(out)).toEqual([
      permission(LOCATION_PERMISSION, { 'android:maxSdkVersion': '30' }),
    ]);
  });

  it('limits an existing declaration and leaves other permissions alone', () => {
    const bluetooth = permission('android.permission.BLUETOOTH_CONNECT');
    const out = setLegacyLocationPermission({
      manifest: { 'uses-permission': [bluetooth, permission(LOCATION_PERMISSION)] },
    });
    expect(locationEntries(out)).toEqual([
      permission(LOCATION_PERMISSION, { 'android:maxSdkVersion': '30' }),
    ]);
    expect(out.manifest['uses-permission']).toContain(bluetooth);
  });

  it('is idempotent when prebuild runs again', () => {
    const once = setLegacyLocationPermission({ manifest: {} });
    const twice = setLegacyLocationPermission(JSON.parse(JSON.stringify(once)));
    expect(twice).toEqual(once);
  });
});
