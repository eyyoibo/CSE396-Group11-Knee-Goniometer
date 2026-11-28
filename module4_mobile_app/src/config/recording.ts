/**
 * @file recording.ts
 * @brief Session recording and history settings.
 */

import { TX_FREQ_HZ } from './protocol';

/** Recording stops adding samples after one hour at 50 Hz (memory guard). */
export const MAX_RECORDING_SAMPLES = TX_FREQ_HZ * 60 * 60;

/** Folder (inside the app's document directory) holding the session files. */
export const SESSIONS_DIR = 'sessions';

/** Index of saved sessions, stored next to the CSV files. */
export const SESSIONS_INDEX_FILE = 'index.json';

/** Maximum points drawn per line in the history chart. */
export const CHART_MAX_POINTS = 300;
