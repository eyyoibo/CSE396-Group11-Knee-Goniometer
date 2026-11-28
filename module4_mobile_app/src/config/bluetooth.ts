/**
 * @file bluetooth.ts
 * @brief Bluetooth Classic SPP connection settings.
 */

/**
 * Connection options for react-native-bluetooth-classic.
 * "binary" delivers raw bytes (base64-encoded) instead of delimited text,
 * which the 28-byte binary telemetry packets require.
 */
export const SPP_CONNECTION_OPTIONS = {
  connectorType: 'rfcomm',
  connectionType: 'binary',
  secure: true,
} as const;

/** Automatic reconnect after an unexpected connection drop. */
export const RECONNECT_MAX_ATTEMPTS = 5;
export const RECONNECT_DELAY_MS = 2000;
