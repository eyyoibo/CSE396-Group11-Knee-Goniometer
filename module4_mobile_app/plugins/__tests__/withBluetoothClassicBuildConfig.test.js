/**
 * @file withBluetoothClassicBuildConfig.test.js
 * @brief The Gradle fix is appended once and targets only the Bluetooth library.
 */

const { addBuildConfigFix, MARKER } = require('../withBluetoothClassicBuildConfig');

const ROOT_GRADLE = 'allprojects {\n  repositories { google() }\n}\n';

describe('addBuildConfigFix', () => {
  it('enables BuildConfig for react-native-bluetooth-classic only', () => {
    const out = addBuildConfigFix(ROOT_GRADLE);
    expect(out.startsWith(ROOT_GRADLE.trimEnd())).toBe(true);
    expect(out).toContain(MARKER);
    expect(out).toContain("subproject.name == 'react-native-bluetooth-classic'");
    expect(out).toContain('buildFeatures.buildConfig = true');
  });

  it('is idempotent when prebuild runs again', () => {
    const once = addBuildConfigFix(ROOT_GRADLE);
    expect(addBuildConfigFix(once)).toBe(once);
  });
});
