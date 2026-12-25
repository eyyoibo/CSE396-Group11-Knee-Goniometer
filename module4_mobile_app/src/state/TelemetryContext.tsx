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
import { Platform } from 'react-native';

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
import { EMPTY_METRICS, LiveMetrics, LiveMetricsTracker } from '../telemetry/LiveMetrics';
import { buildStopSummary, getReps, getTargets, StopSummary } from '../components/targetReps';
import { SessionClock } from '../telemetry/SessionClock';
import { SeriesName, SeriesStore } from '../telemetry/SeriesStore';

/**
 * What the camera pipeline (MotionContext) offers the recording: the CSV
 * camera columns for a packet and the session agreement statistics.
 */
export interface CameraBridge {
  /** Camera columns for a packet received at `nowMs` (empty when no recent camera sample). */
  columns(nowMs: number): CameraColumns | null;
  /** Encoder vs camera agreement of the session, or null without camera data. */
  agreement(): CameraAgreement | null;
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
  sendCommand: (command: Command) => Promise<void>;
  /** Resets the min/max (ROM) range. */
  resetRange: () => void;
  /** A recording is open: started by the first 'S', saved by endSession() or a disconnect. */
  isRecording: boolean;
  recordedSamples: number;
  /** Sends 'P' if streaming, saves the recording and starts a fresh session. */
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
  const [manualKnee, setManualKneeState] = useState<number | null>(null);
  const clockRef = useRef(new SessionClock());
  const [connectionState, setConnectionState] = useState<ConnectionState>(() => client.getState());
  const [metrics, setMetrics] = useState<LiveMetrics>(EMPTY_METRICS);
  const [isStreaming, setIsStreamingState] = useState(false);
  const [stopSummary, setStopSummary] = useState<StopSummary | null>(null);
  const [sessionElapsedMs, setSessionElapsedMs] = useState(0);
  /** Mirrors isStreaming for event callbacks, which would otherwise see a stale value. */
  const streamingRef = useRef(false);
  /** The stream was running when the link dropped; restart it after reconnecting. */
  const resumeAfterReconnectRef = useRef(false);

  const setIsStreaming = useCallback((value: boolean) => {
    streamingRef.current = value;
    setIsStreamingState(value);
  }, []);

  const refresh = useCallback(() => {
    const now = Date.now();
    const snapshot = trackerRef.current.snapshot(now, client.getStats(), client.getLink(now));
    setMetrics(snapshot);
    setSessionElapsedMs(clockRef.current.elapsedMs(now));
    setRecordedSamples(recorderRef.current.sampleCount);
  }, [client]);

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
    const saved = await store.save(finished.summary, finished.samples);
    setSaveError(null);
    setHistoryVersion((v) => v + 1);
    return saved;
  }, [client, store]);

  /** Lets event callbacks reach the latest finishRecording without re-subscribing. */
  const finishRecordingRef = useRef(finishRecording);
  useEffect(() => {
    finishRecordingRef.current = finishRecording;
  }, [finishRecording]);

  useEffect(() => {
    const tracker = trackerRef.current;
    const clock = clockRef.current;

    const offState = client.onStateChange((state) => {
      if (state === 'CONNECTING') {
        // New connection = new session; the firmware boots with its config.h defaults.
        tracker.reset();
        clock.reset();
        series.clear(...ENCODER_SERIES);
        setDeviceSettings(DEFAULT_DEVICE_SETTINGS);
        setManualKneeState(null);
        setStopSummary(null);
      }
      if (state === 'RECONNECTING') {
        // Keep the session; remember whether to restart the stream afterwards.
        resumeAfterReconnectRef.current = streamingRef.current;
        clock.pause(Date.now());
        ENCODER_SERIES.forEach((name) => series.breakLine(name, Date.now()));
        setIsStreaming(false);
      }
      if (state === 'CONNECTED' && resumeAfterReconnectRef.current) {
        // The ESP32 starts idle on a new socket, so send 'S' again.
        resumeAfterReconnectRef.current = false;
        client
          .sendCommand('S')
          .then(() => {
            clock.start(Date.now());
            setIsStreaming(true);
          })
          .catch(() => {
            // The user can press [S] manually; the state shows IDLE.
          });
      }
      if (state === 'DISCONNECTED') {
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
          finishRecordingRef.current().catch((e: unknown) => {
            setSaveError(e instanceof Error ? e.message : String(e));
          });
        }
      }
      setConnectionState(state);
    });
    const offPacket = client.onPacket((packet) => {
      const now = Date.now();
      tracker.addPacket(packet, now);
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
  }, [client, refresh, refreshMs, series, setIsStreaming]);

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
    async (command: Command) => {
      await client.sendCommand(command);
      const now = Date.now();
      switch (command) {
        case 'S':
          setStopSummary(null);
          if (!recorderRef.current.isActive) {
            // The first 'S' of a session starts the recording.
            recorderRef.current.start({
              startedAt: now,
              sourceKind: client.sourceKind,
              deviceName: client.sourceKind === 'bluetooth' ? selectedDevice?.name ?? null : 'Simulation',
              subject: settingsRef.current.subject || null,
              task: settingsRef.current.task || null,
            });
            cameraBridgeRef.current?.resetSession();
            setIsRecording(true);
          }
          clockRef.current.start(now);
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
        case 'Z':
          // The zero point moved, so the old min/max values are meaningless.
          trackerRef.current.resetRange();
          break;
        default:
          break;
      }
      refresh();
    },
    [client, refresh, selectedDevice, series, setIsStreaming],
  );

  const applyDeviceSettings = useCallback(async (next: DeviceSettings) => {
    await client.applyDeviceSettings(next);
    setDeviceSettings({ ...next });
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
    if (streamingRef.current) {
      await client.sendCommand('P');
      const snap = trackerRef.current.snapshot(Date.now(), client.getStats());
      setStopSummary(buildStopSummary(
        snap.leftRange === null ? Number.NaN : snap.leftRange.max,
        snap.rightRange === null ? Number.NaN : snap.rightRange.max,
        getReps(),
        getTargets(),
      ));
      setIsStreaming(false);
    }
    const saved = await finishRecording();
    clockRef.current.reset();
    trackerRef.current.resetRange();
    refresh();
    return saved;
  }, [client, finishRecording, refresh, setIsStreaming]);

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
      resetRange,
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
      resetRange,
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
