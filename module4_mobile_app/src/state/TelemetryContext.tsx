/**
 * @file TelemetryContext.tsx
 * @brief Telemetri istemcisini, canli olcum ozetini ve seans durumunu
 *        ekranlara dagitir.
 *
 * Uygulamada tek bir TelemetryClient vardir; tum ekranlar ona bu context
 * uzerinden erisir. 50 Hz paketler LiveMetricsTracker'da biriktirilir ve
 * ekran UI_REFRESH_MS araliklarla guncellenir (her pakette degil).
 *
 * Firmware komutlara cevap (ACK) gondermez. Bu yuzden akisin acik olup
 * olmadigi uygulama tarafinda tutulur: 'S' basariyla yazilinca acik,
 * 'P' yazilinca ya da baglanti kopunca kapali kabul edilir.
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
import { ConnectionState, DataSource } from '../data/DataSource';
import { MockEsp32Source } from '../data/MockEsp32Source';
import { TelemetryClient } from '../data/TelemetryClient';
import { EMPTY_METRICS, LiveMetrics, LiveMetricsTracker } from '../telemetry/LiveMetrics';
import { SessionClock } from '../telemetry/SessionClock';

export interface TelemetryContextValue {
  client: TelemetryClient;
  connectionState: ConnectionState;
  metrics: LiveMetrics;
  /** 'S' gonderildi ve henuz 'P' / baglanti kopmasi olmadi. */
  isStreaming: boolean;
  /** Akisin acik kaldigi toplam sure (P ile durur, S ile devam eder). */
  sessionElapsedMs: number;
  connect: () => Promise<void>;
  disconnect: () => Promise<void>;
  /** Komutu yazar ve uygulama durumunu gunceller. Hata durumunda firlatir. */
  sendCommand: (command: Command) => Promise<void>;
  /** Min/maks (ROM) araligini sifirlar. */
  resetRange: () => void;
}

const TelemetryContext = createContext<TelemetryContextValue | null>(null);

export interface TelemetryProviderProps {
  children: React.ReactNode;
  /** Veri kaynagi; verilmezse sahte ESP32 kullanilir. */
  source?: DataSource;
  refreshMs?: number;
}

export const TelemetryProvider: React.FC<TelemetryProviderProps> = ({
  children,
  source,
  refreshMs = UI_REFRESH_MS,
}) => {
  const [client] = useState(() => new TelemetryClient(source ?? new MockEsp32Source()));
  const trackerRef = useRef(new LiveMetricsTracker());
  const clockRef = useRef(new SessionClock());
  const [connectionState, setConnectionState] = useState<ConnectionState>(() => client.getState());
  const [metrics, setMetrics] = useState<LiveMetrics>(EMPTY_METRICS);
  const [isStreaming, setIsStreaming] = useState(false);
  const [sessionElapsedMs, setSessionElapsedMs] = useState(0);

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
        // Yeni baglanti = yeni seans.
        tracker.reset();
        clock.reset();
      }
      if (state === 'DISCONNECTED') {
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
  }, [client, refresh, refreshMs]);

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
          // Sifir noktasi degisti; eski min/maks degerleri artik anlamsiz.
          trackerRef.current.resetRange();
          break;
        default:
          break;
      }
      refresh();
    },
    [client, refresh],
  );

  const resetRange = useCallback(() => {
    trackerRef.current.resetRange();
    refresh();
  }, [refresh]);

  const value = useMemo(
    () => ({
      client,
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

/** TelemetryProvider icindeki bilesenlerden telemetriye erisim. */
export function useTelemetry(): TelemetryContextValue {
  const value = useContext(TelemetryContext);
  if (value === null) {
    throw new Error('useTelemetry, TelemetryProvider icinde kullanilmalidir.');
  }
  return value;
}
