/**
 * @file TelemetryContext.tsx
 * @brief Telemetri istemcisini ve canli olcum ozetini ekranlara dagitir.
 *
 * Uygulamada tek bir TelemetryClient vardir; tum ekranlar ona bu context
 * uzerinden erisir. 50 Hz paketler LiveMetricsTracker'da biriktirilir ve
 * ekran UI_REFRESH_MS araliklarla guncellenir (her pakette degil).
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

import { UI_REFRESH_MS } from '../config/ui';
import { ConnectionState, DataSource } from '../data/DataSource';
import { MockEsp32Source } from '../data/MockEsp32Source';
import { TelemetryClient } from '../data/TelemetryClient';
import { EMPTY_METRICS, LiveMetrics, LiveMetricsTracker } from '../telemetry/LiveMetrics';

export interface TelemetryContextValue {
  client: TelemetryClient;
  connectionState: ConnectionState;
  metrics: LiveMetrics;
  /** Min/maks (ROM) araligini sifirlar. */
  resetRange: () => void;
}

const TelemetryContext = createContext<TelemetryContextValue | null>(null);

export interface TelemetryProviderProps {
  children: React.ReactNode;
  /** Veri kaynagi; verilmezse sahte ESP32 kullanilir. */
  source?: DataSource;
  /**
   * true ise acilista baglanir ve 'S' gonderir. Kontrol ekrani gelene kadar
   * Dashboard'un veri gosterebilmesi icin kullanilir.
   */
  autoStart?: boolean;
  refreshMs?: number;
}

export const TelemetryProvider: React.FC<TelemetryProviderProps> = ({
  children,
  source,
  autoStart = false,
  refreshMs = UI_REFRESH_MS,
}) => {
  const [client] = useState(() => new TelemetryClient(source ?? new MockEsp32Source()));
  const trackerRef = useRef(new LiveMetricsTracker());
  const [connectionState, setConnectionState] = useState<ConnectionState>(() => client.getState());
  const [metrics, setMetrics] = useState<LiveMetrics>(EMPTY_METRICS);

  useEffect(() => {
    const tracker = trackerRef.current;

    const offState = client.onStateChange((state) => {
      if (state === 'CONNECTING') {
        tracker.reset();
      }
      setConnectionState(state);
    });
    const offPacket = client.onPacket((packet) => tracker.addPacket(packet, Date.now()));
    const timer = setInterval(() => {
      setMetrics(tracker.snapshot(Date.now(), client.getStats()));
    }, refreshMs);

    if (autoStart) {
      client
        .connect()
        .then(() => client.sendCommand('S'))
        .catch(() => {
          // Baglanti hatasi durum rozetinde gorunur; burada yapilacak bir sey yok.
        });
    }

    return () => {
      clearInterval(timer);
      offState();
      offPacket();
      client.disconnect().catch(() => {});
    };
  }, [client, autoStart, refreshMs]);

  const resetRange = useCallback(() => {
    trackerRef.current.resetRange();
    setMetrics(trackerRef.current.snapshot(Date.now(), client.getStats()));
  }, [client]);

  const value = useMemo(
    () => ({ client, connectionState, metrics, resetRange }),
    [client, connectionState, metrics, resetRange],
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
