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

import { Command } from '../config/protocol';
import { UI_REFRESH_MS } from '../config/ui';
import { ConnectionState, DataSource, DataSourceKind } from '../data/DataSource';
import { MockEsp32Source } from '../data/MockEsp32Source';
import { TelemetryClient } from '../data/TelemetryClient';
import { SessionRecorder } from '../recording/SessionRecorder';
import { SessionSummary } from '../recording/types';
import { BluetoothSppSource } from '../services/BluetoothService';
import { FileSessionStore, SessionStore } from '../storage/SessionStore';
import { EMPTY_METRICS, LiveMetrics, LiveMetricsTracker } from '../telemetry/LiveMetrics';
import { SessionClock } from '../telemetry/SessionClock';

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
  refreshMs = UI_REFRESH_MS,
}) => {
  const [store] = useState<SessionStore>(() => sessionStore ?? new FileSessionStore());
  const recorderRef = useRef(new SessionRecorder());
  const [isRecording, setIsRecording] = useState(false);
  const [recordedSamples, setRecordedSamples] = useState(0);
  const [historyVersion, setHistoryVersion] = useState(0);
  const [saveError, setSaveError] = useState<string | null>(null);
  const [client, setClient] = useState(() => new TelemetryClient(source ?? createSource('mock')));
  const [selectedDevice, setSelectedDevice] = useState<SelectedDevice | null>(null);
  const trackerRef = useRef(new LiveMetricsTracker());
  const clockRef = useRef(new SessionClock());
  const [connectionState, setConnectionState] = useState<ConnectionState>(() => client.getState());
  const [metrics, setMetrics] = useState<LiveMetrics>(EMPTY_METRICS);
  const [isStreaming, setIsStreamingState] = useState(false);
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
    setMetrics(trackerRef.current.snapshot(now, client.getStats()));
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
        // New connection = new session.
        tracker.reset();
        clock.reset();
      }
      if (state === 'RECONNECTING') {
        // Keep the session; remember whether to restart the stream afterwards.
        resumeAfterReconnectRef.current = streamingRef.current;
        clock.pause(Date.now());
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
      tracker.addPacket(packet, Date.now());
      if (streamingRef.current) {
        recorderRef.current.add(packet);
      }
    });
    const timer = setInterval(refresh, refreshMs);

    return () => {
      clearInterval(timer);
      offState();
      offPacket();
      client.disconnect().catch(() => {});
    };
  }, [client, refresh, refreshMs, setIsStreaming]);

  const selectSource = useCallback(
    async (kind: DataSourceKind) => {
      if (kind === client.sourceKind) {
        return;
      }
      await client.disconnect().catch(() => {});
      client.dispose();
      trackerRef.current.reset();
      clockRef.current.reset();
      resumeAfterReconnectRef.current = false;
      setIsStreaming(false);

      const next = new TelemetryClient(createSource(kind));
      next.setTargetDevice(selectedDevice?.address ?? null);
      setConnectionState(next.getState());
      setMetrics(EMPTY_METRICS);
      setSessionElapsedMs(0);
      setClient(next);
    },
    [client, createSource, selectedDevice, setIsStreaming],
  );

  const selectDevice = useCallback(
    (device: SelectedDevice | null) => {
      setSelectedDevice(device);
      client.setTargetDevice(device?.address ?? null);
    },
    [client],
  );

  const connect = useCallback(() => client.connect(), [client]);

  const disconnect = useCallback(() => client.disconnect(), [client]);

  const sendCommand = useCallback(
    async (command: Command) => {
      await client.sendCommand(command);
      const now = Date.now();
      switch (command) {
        case 'S':
          if (!recorderRef.current.isActive) {
            // The first 'S' of a session starts the recording.
            recorderRef.current.start({
              startedAt: now,
              sourceKind: client.sourceKind,
              deviceName: client.sourceKind === 'bluetooth' ? selectedDevice?.name ?? null : 'Simulation',
            });
            setIsRecording(true);
          }
          clockRef.current.start(now);
          setIsStreaming(true);
          break;
        case 'P':
          clockRef.current.pause(now);
          setIsStreaming(false);
          break;
        case 'Z':
          // The zero point moved, so the old min/max values are meaningless.
          trackerRef.current.resetRange();
          break;
        default:
          break;
      }
      refresh();
    },
    [client, refresh, selectedDevice, setIsStreaming],
  );

  const endSession = useCallback(async () => {
    if (streamingRef.current) {
      await client.sendCommand('P');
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
    }),
    [
      client,
      selectSource,
      selectedDevice,
      selectDevice,
      connectionState,
      metrics,
      isStreaming,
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
