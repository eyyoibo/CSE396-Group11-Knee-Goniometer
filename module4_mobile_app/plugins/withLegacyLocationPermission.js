/**
 * @file withLegacyLocationPermission.js
 * @brief Expo config plugin: limits ACCESS_FINE_LOCATION to Android 11 and older.
 *
 * Bluetooth Classic discovery needs location permission only up to Android 11
 * (API 30). From Android 12 the app uses BLUETOOTH_SCAN, which the Bluetooth
 * library already declares with "neverForLocation". Declaring location with
 * maxSdkVersion="30" keeps the app from holding (or being granted) location
 * access on newer phones. The app's own declaration has the highest priority
 * in the Android manifest merge, so its maxSdkVersion wins over the library's.
 */

const { withAndroidManifest } = require('expo/config-plugins');

const LOCATION_PERMISSION = 'android.permission.ACCESS_FINE_LOCATION';
const MAX_SDK_VERSION = '30';

/**
 * Adds or updates the location permission entry in a parsed AndroidManifest
 * (the xml2js shape Expo uses). Returns the same object, changed in place.
 */
function setLegacyLocationPermission(androidManifest) {
  const { manifest } = androidManifest;
  if (!Array.isArray(manifest['uses-permission'])) {
    manifest['uses-permission'] = [];
  }
  const permissions = manifest['uses-permission'];
  const existing = permissions.filter((p) => p.$ && p.$['android:name'] === LOCATION_PERMISSION);
  if (existing.length === 0) {
    permissions.push({
      $: { 'android:name': LOCATION_PERMISSION, 'android:maxSdkVersion': MAX_SDK_VERSION },
    });
  } else {
    existing.forEach((p) => {
      p.$['android:maxSdkVersion'] = MAX_SDK_VERSION;
    });
  }
  return androidManifest;
}

const withLegacyLocationPermission = (config) => withAndroidManifest(config, (cfg) => {
  setLegacyLocationPermission(cfg.modResults);
  return cfg;
});

module.exports = withLegacyLocationPermission;
module.exports.setLegacyLocationPermission = setLegacyLocationPermission;
module.exports.LOCATION_PERMISSION = LOCATION_PERMISSION;
