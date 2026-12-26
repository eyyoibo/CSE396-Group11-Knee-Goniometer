/**
 * @file TelemetryContext.tsx
 * @brief Provides the telemetry client, the live measurement summary and
 *        the session state to the screens.
 *
 * The app has a single TelemetryClient; every screen reaches it through
 * this context. 50 Hz packets are accumulated in LiveMetricsTracker and the
 * screen is refreshed every UI_REFRESH_MS (not on every packet).
 *
 * The firmware does not acknowledge commands. The streaming state is
 * therefore tracked on the app side: streaming once 'S' is written
 * successfully, stopped once 'P' is written or the connection drops.
 */

import React, {
  createContext,
  useCallback,
  useContext,
  useEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import { AppState, Platform } from 'react-native';

import { Command } from '../config/protocol';
import { UI_REFRESH_MS } from '../config/ui';
import { ConnectionState, DataSource, DataSourceKind } from '../data/DataSource';
import { MockEsp32Source } from '../data/MockEsp32Source';
import { TelemetryClient } from '../data/TelemetryClient';
import { DEFAULT_DEVICE_SETTINGS, DeviceSettings } from '../protocol/deviceCommands';
import { CameraColumns, SessionRecorder } from '../recording/SessionRecorder';
import { CameraAgreement, SessionSummary } from '../recording/types';
import { BluetoothSppSource, isBluetoothSupported } from '../services/BluetoothService';
import { requestBluetoothPermissions } from '../services/permissions';
import { AppSettings, DEFAULT_SETTINGS } from '../settings/settings';
import { FileSessionStore, MemorySessionStore, SessionStore } from '../storage/SessionStore';
import { FileSettingsStore, MemorySettingsStore, SettingsStore } from '../storage/SettingsStore';
import { EMPTY_METRICS, LiveMetrics, LiveMetricsTracker, withoutAngles } from '../telemetry/LiveMetrics';
import { buildStopSummary, getReps, getTargets, resetReps, StopSummary } from '../components/targetReps';
import { SessionClock } from '../telemetry/SessionClock';
import { SeriesName, SeriesStore } from '../telemetry/SeriesStore';
import { DeviceNotice, ZERO_NOTICE, Zeroing } from '../telemetry/Zeroing';
import { ZeroState } from '../../modules/knee-goniometer';

/** 'Z' is only sent by toggleZero(), while the knees keep still. */
export type StreamCommand = Exclude<Command, 'Z'>;

/** How long the news that all went well stays (ms). */
const NEWS_MS = 5000;
/** The clock of the board only goes back by this much when it was switched off (ms). */
const RESTART_MS = 1000;

/**
 * What the camera pipeline (MotionContext) offers the recording: the CSV
 * camera columns for a packet and the session agreement statistics.
 */
export interface CameraBridge {
  /** Camera columns for a packet received at `nowMs` (empty when no recent camera sample). */
  columns(nowMs: number): CameraColumns | null;
  /** Encoder vs camera agreement of the session, or null without camera data. */
  agreement(): CameraAgreement | null;
  /** 'phone', 'simulated', or null while the camera is off. */
  source(): string | null;
  /** A new recording starts: restart the session statistics. */
  resetSession(): void;
}

const ENCODER_SERIES: SeriesName[] = [
  'leftAngle', 'rightAngle', 'leftCount', 'rightCount', 'leftVelocity', 'rightVelocity',
];

/** The Bluetooth device chosen on the Connect screen. */
export interface SelectedDevice {
  name: string;
  address: string;
}

export interface TelemetryContextValue {
  client: TelemetryClient;
  /** 'mock' = built-in simulation, 'bluetooth' = real ESP32 over SPP. */
  sourceKind: DataSourceKind;
  /** Switches between simulation and Bluetooth; disconnects and starts a new session. */
  selectSource: (kind: DataSourceKind) => Promise<void>;
  selectedDevice: SelectedDevice | null;
  /** Chooses the Bluetooth device that connect() will open. */
  selectDevice: (device: SelectedDevice | null) => void;
  connectionState: ConnectionState;
  metrics: LiveMetrics;
  /** 'S' was sent and no 'P' or disconnect has happened since. */
  isStreaming: boolean;
  /** Filled when measurement stops, before the range is cleared. */
  stopSummary: StopSummary | null;
  /** Total time spent streaming (stops on P, resumes on S). */
  sessionElapsedMs: number;
  connect: () => Promise<void>;
  disconnect: () => Promise<void>;
  /** Writes the command and updates app state. Throws on failure. */
  sendCommand: (command: StreamCommand) => Promise<void>;
  /** Waits until both knees keep still and sets the zero; a second call cancels it. */
  toggleZero: () => Promise<void>;
  isZeroing: boolean;
  /** When both straight knees were taken as 0 degrees; null = not since connecting. */
  zeroSetAt: number | null;
  /** About the zero or the settings of the board. */
  deviceNotice: DeviceNotice | null;
  /** Resets the min/max (ROM) range. */
  resetRange: () => void;
  /** Starts a recording, and the stream if it is paused. */
  startRecording: () => Promise<void>;
  /** A recording is open: startRecording() until endSession() or a disconnect. */
  isRecording: boolean;
  recordedSamples: number;
  /** Saves the recording; the stream goes on. */
  endSession: () => Promise<SessionSummary | null>;
  sessionStore: SessionStore;
  /** Increments whenever the saved sessions change, so History can reload. */
  historyVersion: number;
  notifyHistoryChanged: () => void;
  /** Error from the last automatic save (e.g. on disconnect), if any. */
  saveError: string | null;
  settings: AppSettings;
  /** Changes and persists settings. */
  updateSettings: (patch: Partial<AppSettings>) => void;
  /** Full-rate time series for the charts (read outside React state). */
  series: SeriesStore;
  /** Settings the device runs with: the defaults after connecting, then what was applied. */
  deviceSettings: DeviceSettings;
  /** Validates and sends R / F / G / D / C. Throws (nothing sent) on an invalid value. */
  applyDeviceSettings: (settings: DeviceSettings) => Promise<void>;
  /** The camera pipeline registers itself here; returns an unregister function. */
  registerCameraBridge: (bridge: CameraBridge) => () => void;
  /** Simulator only: hold the knees at an angle (dragging the figure), null = automatic motion. */
  setManualKnee: (angleDeg: number | null) => void;
  manualKnee: number | null;
}

const TelemetryContext = createContext<TelemetryContextValue | null>(null);

export interface TelemetryProviderProps {
  children: React.ReactNode;
  /** Initial data source; defaults to createSource('mock'). */
  source?: DataSource;
  /** Builds a source when the user switches kind; replaceable in tests. */
  createSource?: (kind: DataSourceKind) => DataSource;
  /** Where sessions are saved; defaults to CSV files in the app's documents. */
  sessionStore?: SessionStore;
  /** Where settings are kept; defaults to a JSON file in the app's documents. */
  settingsStore?: SettingsStore;
  refreshMs?: number;
}

export function createDefaultSource(kind: DataSourceKind): DataSource {
  return kind === 'bluetooth' ? new BluetoothSppSource() : new MockEsp32Source();
}

export const TelemetryProvider: React.FC<TelemetryProviderProps> = ({
  children,
  source,
  createSource = createDefaultSource,
  sessionStore,
  settingsStore,
  refreshMs = UI_REFRESH_MS,
}) => {
  // The web build (a layout preview) has no file system: it keeps sessions and settings in memory.
  const web = Platform.OS === 'web';
  const [store] = useState<SessionStore>(() => sessionStore ?? (web ? new MemorySessionStore() : new FileSessionStore()));
  const [prefs] = useState<SettingsStore>(() => settingsStore ?? (web ? new MemorySettingsStore() : new FileSettingsStore()));
  const [settings, setSettings] = useState<AppSettings>(DEFAULT_SETTINGS);
  const settingsRef = useRef<AppSettings>(DEFAULT_SETTINGS);
  /** An explicit `source` prop (tests) wins over the saved source choice. */
  const [restoreSource] = useState(() => source === undefined);
  const recorderRef = useRef(new SessionRecorder());
  const [isRecording, setIsRecording] = useState(false);
  const [recordedSamples, setRecordedSamples] = useState(0);
  const [historyVersion, setHistoryVersion] = useState(0);
  const [saveError, setSaveError] = useState<string | null>(null);
  const [client, setClient] = useState(() => new TelemetryClient(source ?? createSource('mock')));
  /** Latest client for async flows (startup restore) that outlive a render. */
  const clientRef = useRef(client);
  /** The client whose state/packet listeners are currently attached. */
  const subscribedClientRef = useRef<TelemetryClient | null>(null);
  /** Client to auto-connect as soon as its listeners are attached. */
  const autoConnectClientRef = useRef<TelemetryClient | null>(null);
  const [selectedDevice, setSelectedDevice] = useState<SelectedDevice | null>(null);
  const trackerRef = useRef(new LiveMetricsTracker());
  const [series] = useState(() => new SeriesStore());
  const cameraBridgeRef = useRef<CameraBridge | null>(null);
  const [deviceSettings, setDeviceSettings] = useState<DeviceSettings>(DEFAULT_DEVICE_SETTINGS);
  /** For the metadata of a recording that ends in an event callback. */
  const deviceSettingsRef = useRef(deviceSettings);
  useEffect(() => {
    deviceSettingsRef.current = deviceSettings;
  }, [deviceSettings]);
  const [manualKnee, setManualKneeState] = useState<number | null>(null);
  const clockRef = useRef(new SessionClock());
  const [connectionState, setConnectionState] = useState<ConnectionState>(() => client.getState());
  const [metrics, setMetrics] = useState<LiveMetrics>(EMPTY_METRICS);
  const [isStreaming, setIsStreamingState] = useState(false);
  const [stopSummary, setStopSummary] = useState<StopSummary | null>(null);
  const [sessionElapsedMs, setSessionElapsedMs] = useState(0);
  const [zeroing] = useState(() => new Zeroing());
  const [isZeroing, setIsZeroing] = useState(false);
  const [zeroSetAt, setZeroSetAt] = useState<number | null>(null);
  const [deviceNotice, setDeviceNotice] = useState<DeviceNotice | null>(null);
  const newsUntilRef = useRef(Number.POSITIVE_INFINITY);
  /** Clock of the board in the last packet. */
  const boardTimeRef = useRef(Number.NEGATIVE_INFINITY);
  /** Mirrors isStreaming for event callbacks, which would otherwise see a stale value. */
  const streamingRef = useRef(false);
  /** The stream was running when the link dropped; restart it after reconnecting. */
  const resumeAfterReconnectRef = useRef(false);

  const setIsStreaming = useCallback((value: boolean) => {
    streamingRef.current = value;
    setIsStreamingState(value);
  }, []);

  /** `brief`: goes away by itself. */
  const showNotice = useCallback((notice: DeviceNotice | null, brief = false) => {
    newsUntilRef.current = brief ? Date.now() + NEWS_MS : Number.POSITIVE_INFINITY;
    setDeviceNotice(notice);
  }, []);

  const stopZeroing = useCallback(() => {
    zeroing.cancel();
    client.setStanding(false);
    setIsZeroing(false);
  }, [client, zeroing]);

  const followZeroing = useCallback((state: number) => {
    if (state === ZeroState.send) {
      client.sendCommand('Z').catch(() => {
        // The check that follows says that the board does not read 0.
      });
      return;
    }
    if (zeroing.active) {
      return;
    }
    stopZeroing();
    if (state === ZeroState.done) {
      // Angles, curves and pairs from before belong to another zero.
      setZeroSetAt(Date.now());
      trackerRef.current.resetRange();
      series.clear(...ENCODER_SERIES);
      client.history.reset();
      cameraBridgeRef.current?.resetSession();
      resetReps();
      showNotice(ZERO_NOTICE.done, true);
    } else if (state === ZeroState.moved) {
      showNotice(ZERO_NOTICE.moved);
    } else if (state === ZeroState.noData) {
      showNotice(ZERO_NOTICE.noData);
    } else {
      setZeroSetAt(null);
      showNotice(ZERO_NOTICE.refused);
    }
  }, [client, series, showNotice, stopZeroing, zeroing]);

  /** The board keeps settings until it is switched off, so nobody knows what it was told before. */
  const sendSavedSettings = useCallback(async () => {
    const saved = settingsRef.current.device;
    try {
      await client.applyDeviceSettings(saved);
      setDeviceSettings({ ...saved });
    } catch (e) {
      showNotice({
        tone: 'warn', text: `The board did not take all settings. ${e instanceof Error ? e.message : String(e)}`,
      });
    }
  }, [client, showNotice]);

  const refresh = useCallback(() => {
    const now = Date.now();
    if (zeroing.active) {
      followZeroing(zeroing.tick(now));
    }
    if (now > newsUntilRef.current) {
      showNotice(null);
    }
    const snapshot = trackerRef.current.snapshot(now, client.getStats(), client.getLink(now));
    const silent = streamingRef.current && trackerRef.current.isSilent(now, deviceSettingsRef.current.rateHz);
    // Pause keeps the last numbers; a board that is gone or falls silent does not.
    setMetrics(silent || client.getState() !== 'CONNECTED' ? { ...withoutAngles(snapshot), silent } : snapshot);
    setSessionElapsedMs(clockRef.current.elapsedMs(now));
    setRecordedSamples(recorderRef.current.sampleCount);
  }, [client, followZeroing, showNotice, zeroing]);

  /** Closes the open recording and saves it (no-op if nothing was recorded). */
  const finishRecording = useCallback(async (): Promise<SessionSummary | null> => {
    const now = Date.now();
    clockRef.current.pause(now);
    const finished = recorderRef.current.finish(
      clockRef.current.elapsedMs(now),
      client.getStats().lostPackets,
      cameraBridgeRef.current?.agreement() ?? null,
    );
    setIsRecording(false);
    setRecordedSamples(0);
    if (finished === null) {
      return null;
    }
    const cameraSource = cameraBridgeRef.current?.source() ?? null;
    const saved = await store.save(finished.summary, finished.samples, {
      device: deviceSettingsRef.current,
      ...(cameraSource === null ? {} : { camera: { ...settingsRef.current.camera, source: cameraSource } }),
    });
    setSaveError(null);
    setHistoryVersion((v) => v + 1);
    return saved;
  }, [client, store]);

  /** Lets event callbacks reach the latest finishRecording without re-subscribing. */
  const finishRecordingRef = useRef(finishRecording);
  useEffect(() => {
    finishRecordingRef.current = finishRecording;
  }, [finishRecording]);

  /** Ends the recording because the app has to; says so. */
  const endForced = useCallback(async (why: string) => {
    try {
      const saved = await finishRecordingRef.current();
      showNotice({
        tone: 'warn',
        text: saved === null
          ? `${why}, so the recording was ended. It had no values yet, so nothing is saved.`
          : `${why}, so the recording was ended. It is saved in History.`,
      });
    } catch (e) {
      showNotice(null);
      setSaveError(e instanceof Error ? e.message : String(e));
    }
  }, [showNotice]);

  useEffect(() => {
    const tracker = trackerRef.current;
    const clock = clockRef.current;

    let lastState = client.getState();

    const offState = client.onStateChange((state) => {
      if (state === 'CONNECTING') {
        // New connection = new session; the firmware boots with its config.h defaults.
        tracker.reset();
        clock.reset();
        series.clear(...ENCODER_SERIES);
        setDeviceSettings(DEFAULT_DEVICE_SETTINGS);
        setManualKneeState(null);
        setStopSummary(null);
        setZeroSetAt(null);
        showNotice(null);
        boardTimeRef.current = Number.NEGATIVE_INFINITY;
      }
      if (zeroing.active && state !== 'CONNECTED') {
        stopZeroing();
        setZeroSetAt(null);
        showNotice({
          tone: 'warn', text: 'The zero was not set, because the connection ended. Connect and press Zero again.',
        });
      }
      if (state === 'RECONNECTING') {
        // Keep the session; remember whether to restart the stream afterwards.
        resumeAfterReconnectRef.current = streamingRef.current;
        clock.pause(Date.now());
        ENCODER_SERIES.forEach((name) => series.breakLine(name, Date.now()));
        setIsStreaming(false);
        if (recorderRef.current.isActive) {
          showNotice({ tone: 'warn', text: 'The connection is lost. The recording waits and goes on when the board is back.' });
        }
      }
      if (state === 'CONNECTED' && lastState === 'CONNECTING') {
        sendSavedSettings();
      }
      lastState = state;
      if (state === 'CONNECTED' && resumeAfterReconnectRef.current) {
        // The ESP32 starts idle on a new socket, so send 'S' again.
        resumeAfterReconnectRef.current = false;
        client
          .sendCommand('S')
          .then(() => {
            clock.start(Date.now());
            tracker.expectPackets(Date.now());
            setIsStreaming(true);
            if (recorderRef.current.isActive) {
              showNotice({ tone: 'warn', text: 'The board is back and the recording goes on. The time in between is missing.' }, true);
            }
          })
          .catch(() => {
            showNotice({ tone: 'warn', text: 'The board is back, but it did not start to send. Press Start.' });
          });
      }
      if (state === 'DISCONNECTED') {
        setZeroSetAt(null);
        resumeAfterReconnectRef.current = false;
        clock.pause(Date.now());
        if (streamingRef.current) {
          const snap = tracker.snapshot(Date.now(), client.getStats());
          setStopSummary(buildStopSummary(
            snap.leftRange === null ? Number.NaN : snap.leftRange.max,
            snap.rightRange === null ? Number.NaN : snap.rightRange.max,
            getReps(),
            getTargets(),
          ));
        }
        setIsStreaming(false);
        if (recorderRef.current.isActive) {
          // The session is over; keep what was recorded.
          endForced('The connection ended');
        }
      }
      setConnectionState(state);
    });
    const offPacket = client.onPacket((packet) => {
      const now = Date.now();
      tracker.addPacket(packet, now);
      if (packet.timestampMs + RESTART_MS < boardTimeRef.current) {
        // It was switched off while the link was down, and has forgotten everything.
        setZeroSetAt(null);
        sendSavedSettings();
        showNotice({
          tone: 'warn',
          text: `The board was switched off, so its zero is lost. ${recorderRef.current.isActive ? 'End the recording. ' : ''}Stand with both knees straight and press Zero.`,
        });
      }
      boardTimeRef.current = packet.timestampMs;
      if (zeroing.active) {
        followZeroing(zeroing.packet(packet, now));
      }
      const d = tracker.latestDeltas();
      series.push('leftAngle', now, packet.leftAngle);
      series.push('rightAngle', now, packet.rightAngle);
      series.push('leftCount', now, packet.leftCount);
      series.push('rightCount', now, packet.rightCount);
      series.push('leftVelocity', now, d.left);
      series.push('rightVelocity', now, d.right);
      if (streamingRef.current) {
        recorderRef.current.add(packet, cameraBridgeRef.current?.columns(now) ?? null);
      }
    });
    const timer = setInterval(refresh, refreshMs);

    // Connect only once this client's listeners exist, so no state change is missed.
    subscribedClientRef.current = client;
    if (autoConnectClientRef.current === client) {
      autoConnectClientRef.current = null;
      client.connect().catch(() => {
        // A failed attempt leaves the app disconnected; the Connect tab shows it.
      });
    }

    return () => {
      subscribedClientRef.current = null;
      clearInterval(timer);
      offState();
      offPacket();
      client.disconnect().catch(() => {});
    };
  }, [client, endForced, followZeroing, refresh, refreshMs, sendSavedSettings, series, setIsStreaming, showNotice, stopZeroing, zeroing]);

  const updateSettings = useCallback((patch: Partial<AppSettings>) => {
    const next = { ...settingsRef.current, ...patch };
    settingsRef.current = next;
    setSettings(next);
    prefs.save(next).catch(() => {
      // Not fatal: the setting still applies for this run.
    });
  }, [prefs]);

  /** Replaces the client with one for `kind` (no-op if already that kind) and targets `device`. */
  const switchSource = useCallback(
    async (kind: DataSourceKind, device: SelectedDevice | null): Promise<TelemetryClient> => {
      const current = clientRef.current;
      if (kind === current.sourceKind) {
        current.setTargetDevice(device?.address ?? null);
        return current;
      }
      await current.disconnect().catch(() => {});
      current.dispose();
      trackerRef.current.reset();
      clockRef.current.reset();
      resumeAfterReconnectRef.current = false;
      setIsStreaming(false);

      const next = new TelemetryClient(createSource(kind));
      next.setTargetDevice(device?.address ?? null);
      clientRef.current = next;
      setConnectionState(next.getState());
      setMetrics(EMPTY_METRICS);
      setSessionElapsedMs(0);
      setClient(next);
      return next;
    },
    [createSource, setIsStreaming],
  );

  const selectSource = useCallback(
    async (kind: DataSourceKind) => {
      await switchSource(kind, selectedDevice);
      updateSettings({ lastSourceKind: kind });
    },
    [switchSource, selectedDevice, updateSettings],
  );

  const selectDevice = useCallback(
    (device: SelectedDevice | null) => {
      setSelectedDevice(device);
      clientRef.current.setTargetDevice(device?.address ?? null);
      updateSettings({ lastDevice: device });
    },
    [updateSettings],
  );

  /* Startup: load settings, restore the last source and device, auto-connect. */
  const switchSourceRef = useRef(switchSource);
  useEffect(() => {
    switchSourceRef.current = switchSource;
  }, [switchSource]);

  useEffect(() => {
    let active = true;
    (async () => {
      const loaded = await prefs.load();
      if (!active) {
        return;
      }
      settingsRef.current = loaded;
      setSettings(loaded);
      if (!restoreSource || loaded.lastSourceKind !== 'bluetooth' || !isBluetoothSupported()) {
        return;
      }
      const next = await switchSourceRef.current('bluetooth', loaded.lastDevice);
      if (!active) {
        return;
      }
      setSelectedDevice(loaded.lastDevice);
      if (loaded.autoConnect && loaded.lastDevice !== null) {
        const permission = await requestBluetoothPermissions();
        if (active && permission.canConnect) {
          if (subscribedClientRef.current === next) {
            await next.connect().catch(() => {});
          } else {
            autoConnectClientRef.current = next; // the subscription effect connects it
          }
        }
      }
    })().catch(() => {
      // Startup restore is best effort; the app works with the defaults.
    });
    return () => {
      active = false;
    };
  }, [prefs, restoreSource]);

  const connect = useCallback(() => client.connect(), [client]);

  const disconnect = useCallback(() => client.disconnect(), [client]);

  const sendCommand = useCallback(
    async (command: StreamCommand) => {
      await client.sendCommand(command);
      const now = Date.now();
      switch (command) {
        case 'S':
          setStopSummary(null);
          clockRef.current.start(now);
          trackerRef.current.expectPackets(now);
          setIsStreaming(true);
          break;
        case 'P': {
          const snap = trackerRef.current.snapshot(now, client.getStats());
          setStopSummary(buildStopSummary(
            snap.leftRange === null ? Number.NaN : snap.leftRange.max,
            snap.rightRange === null ? Number.NaN : snap.rightRange.max,
            getReps(),
            getTargets(),
          ));
          clockRef.current.pause(now);
          ENCODER_SERIES.forEach((name) => series.breakLine(name, now));
          setIsStreaming(false);
          break;
        }
        default:
          break;
      }
      refresh();
    },
    [client, refresh, series, setIsStreaming],
  );

  const toggleZero = useCallback(async () => {
    if (zeroing.active) {
      stopZeroing();
      showNotice(ZERO_NOTICE.cancelled, true);
      return;
    }
    if (client.getState() !== 'CONNECTED' || recorderRef.current.isActive) {
      return;
    }
    if (!streamingRef.current) {
      await sendCommand('S');
    }
    client.setManualKnee(null);
    setManualKneeState(null);
    client.setStanding(true);
    zeroing.start(Date.now());
    setIsZeroing(true);
    showNotice(ZERO_NOTICE.waiting);
  }, [client, sendCommand, showNotice, stopZeroing, zeroing]);

  const startRecording = useCallback(async () => {
    if (client.getState() !== 'CONNECTED' || zeroing.active || recorderRef.current.isActive) {
      return;
    }
    if (!streamingRef.current) {
      await sendCommand('S');
      // Meanwhile the connection may be lost, or a second press was faster.
      if (client.getState() !== 'CONNECTED' || recorderRef.current.isActive) {
        return;
      }
    }
    const now = Date.now();
    recorderRef.current.start({
      startedAt: now,
      sourceKind: client.sourceKind,
      deviceName: client.sourceKind === 'bluetooth' ? selectedDevice?.name ?? null : 'Simulation',
      subject: settingsRef.current.subject || null,
      profileId: settingsRef.current.profileId,
      task: settingsRef.current.task || null,
    });
    cameraBridgeRef.current?.resetSession();
    clockRef.current.reset();
    clockRef.current.start(now);
    setIsRecording(true);
    setSaveError(null);
  }, [client, selectedDevice, sendCommand, zeroing]);

  /* In the background the phone stops the timers and may end the app: nothing measured may get lost. */
  useEffect(() => {
    const subscription = AppState.addEventListener('change', (next) => {
      if (next !== 'background') {
        return;
      }
      if (zeroing.active) {
        stopZeroing();
        showNotice(ZERO_NOTICE.cancelled);
      }
      if (recorderRef.current.isActive) {
        endForced('The app went to the background').then(() => {
          clockRef.current.reset();
          if (streamingRef.current) {
            clockRef.current.start(Date.now());
          }
        });
      }
    });
    return () => subscription.remove();
  }, [endForced, showNotice, stopZeroing, zeroing]);

  const applyDeviceSettings = useCallback(async (next: DeviceSettings) => {
    await client.applyDeviceSettings(next);
    setDeviceSettings({ ...next });
    // Another filter, ratio or direction makes other angles of the same position.
    setZeroSetAt(null);
    if (next.ratio !== deviceSettings.ratio || next.leftDirection !== deviceSettings.leftDirection
      || next.rightDirection !== deviceSettings.rightDirection || next.clamp !== deviceSettings.clamp) {
      // The angle scale changed, so the old range no longer applies.
      trackerRef.current.resetRange();
    }
    refresh();
  }, [client, deviceSettings, refresh]);

  const registerCameraBridge = useCallback((bridge: CameraBridge) => {
    cameraBridgeRef.current = bridge;
    return () => {
      if (cameraBridgeRef.current === bridge) {
        cameraBridgeRef.current = null;
      }
    };
  }, []);

  const setManualKnee = useCallback((angleDeg: number | null) => {
    client.setManualKnee(angleDeg);
    setManualKneeState(client.supportsManualKnee ? angleDeg : null);
  }, [client]);

  const endSession = useCallback(async () => {
    const saved = await finishRecording();
    clockRef.current.reset();
    if (streamingRef.current) {
      clockRef.current.start(Date.now());
    }
    trackerRef.current.resetRange();
    refresh();
    return saved;
  }, [finishRecording, refresh]);

  const notifyHistoryChanged = useCallback(() => setHistoryVersion((v) => v + 1), []);

  const resetRange = useCallback(() => {
    trackerRef.current.resetRange();
    refresh();
  }, [refresh]);

  const value = useMemo(
    () => ({
      client,
      sourceKind: client.sourceKind,
      selectSource,
      selectedDevice,
      selectDevice,
      connectionState,
      metrics,
      isStreaming,
      stopSummary,
      sessionElapsedMs,
      connect,
      disconnect,
      sendCommand,
      toggleZero,
      isZeroing,
      zeroSetAt,
      deviceNotice,
      resetRange,
      startRecording,
      isRecording,
      recordedSamples,
      endSession,
      sessionStore: store,
      historyVersion,
      notifyHistoryChanged,
      saveError,
      settings,
      updateSettings,
      series,
      deviceSettings,
      applyDeviceSettings,
      registerCameraBridge,
      setManualKnee,
      manualKnee,
    }),
    [
      series,
      deviceSettings,
      applyDeviceSettings,
      registerCameraBridge,
      setManualKnee,
      manualKnee,
      client,
      selectSource,
      selectedDevice,
      selectDevice,
      connectionState,
      metrics,
      isStreaming,
      stopSummary,
      sessionElapsedMs,
      connect,
      disconnect,
      sendCommand,
      toggleZero,
      isZeroing,
      zeroSetAt,
      deviceNotice,
      resetRange,
      startRecording,
      isRecording,
      recordedSamples,
      endSession,
      store,
      historyVersion,
      notifyHistoryChanged,
      saveError,
      settings,
      updateSettings,
    ],
  );

  return <TelemetryContext.Provider value={value}>{children}</TelemetryContext.Provider>;
};

/** Access to telemetry from components inside TelemetryProvider. */
export function useTelemetry(): TelemetryContextValue {
  const value = useContext(TelemetryContext);
  if (value === null) {
    throw new Error('useTelemetry must be used inside a TelemetryProvider.');
  }
  return value;
}
