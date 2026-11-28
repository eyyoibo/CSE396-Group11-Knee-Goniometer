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
import { BluetoothSppSource } from '../services/BluetoothService';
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
}

const TelemetryContext = createContext<TelemetryContextValue | null>(null);

export interface TelemetryProviderProps {
  children: React.ReactNode;
  /** Initial data source; defaults to createSource('mock'). */
  source?: DataSource;
  /** Builds a source when the user switches kind; replaceable in tests. */
  createSource?: (kind: DataSourceKind) => DataSource;
  refreshMs?: number;
}

export function createDefaultSource(kind: DataSourceKind): DataSource {
  return kind === 'bluetooth' ? new BluetoothSppSource() : new MockEsp32Source();
}

export const TelemetryProvider: React.FC<TelemetryProviderProps> = ({
  children,
  source,
  createSource = createDefaultSource,
  refreshMs = UI_REFRESH_MS,
}) => {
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
  }, [client]);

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
      }
      setConnectionState(state);
    });
    const offPacket = client.onPacket((packet) => tracker.addPacket(packet, Date.now()));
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
    [client, refresh, setIsStreaming],
  );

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
