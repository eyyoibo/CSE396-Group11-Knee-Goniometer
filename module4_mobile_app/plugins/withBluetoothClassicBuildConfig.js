/**
 * @file withBluetoothClassicBuildConfig.js
 * @brief Expo config plugin: re-enables BuildConfig for react-native-bluetooth-classic.
 *
 * The library imports kjd.reactnative.bluetooth.BuildConfig, but Android
 * Gradle Plugin 8+ no longer generates BuildConfig for library modules by
 * default, so the build fails with "cannot find symbol BuildConfig".
 * This plugin adds a small block to the generated android/build.gradle that
 * turns the feature back on for that one library. Because it runs during
 * prebuild, the fix survives `npm install` and regenerating android/.
 */

const { withProjectBuildGradle } = require('expo/config-plugins');

const MARKER = '// @generated withBluetoothClassicBuildConfig';

const SNIPPET = `
${MARKER}
// react-native-bluetooth-classic uses BuildConfig, which AGP 8+ no longer
// generates for library modules by default.
subprojects { subproject ->
  if (subproject.name == 'react-native-bluetooth-classic') {
    subproject.plugins.withId('com.android.library') {
      subproject.android.buildFeatures.buildConfig = true
    }
  }
}
`;

/** Appends the snippet once; running prebuild again does not duplicate it. */
function addBuildConfigFix(contents) {
  return contents.includes(MARKER) ? contents : `${contents.trimEnd()}\n${SNIPPET}`;
}

const withBluetoothClassicBuildConfig = (config) => withProjectBuildGradle(config, (cfg) => {
  if (cfg.modResults.language !== 'groovy') {
    throw new Error('withBluetoothClassicBuildConfig: expected a Groovy android/build.gradle');
  }
  cfg.modResults.contents = addBuildConfigFix(cfg.modResults.contents);
  return cfg;
});

module.exports = withBluetoothClassicBuildConfig;
module.exports.addBuildConfigFix = addBuildConfigFix;
module.exports.MARKER = MARKER;
