/**
 * @file renderWithTelemetry.tsx
 * @brief Ekran testleri icin yardimcilar (uygulama koduna dahil degildir).
 *
 * Ekrani gurultusuz, kayipsiz ve aninda baglanan bir sahte ESP32 ile
 * TelemetryProvider icinde cizer; context'e testten erisim saglar.
 * Sahte zamanlayicilarla (jest.useFakeTimers) birlikte kullanilir.
 */

import { act, render } from '@testing-library/react-native';
import React from 'react';

import { MockEsp32Options, MockEsp32Source } from '../data/MockEsp32Source';
import { TelemetryContextValue, TelemetryProvider, useTelemetry } from '../state/TelemetryContext';

export async function renderWithTelemetry(ui: React.ReactElement, options: MockEsp32Options = {}) {
  const source = new MockEsp32Source({ connectDelayMs: 0, random: () => 0.5, ...options });
  const ref: { current: TelemetryContextValue | null } = { current: null };

  const Probe = () => {
    ref.current = useTelemetry();
    return null;
  };

  const result = await render(
    <TelemetryProvider source={source}>
      {ui}
      <Probe />
    </TelemetryProvider>,
  );

  const telemetry = () => {
    if (ref.current === null) {
      throw new Error('Telemetri context hazir degil.');
    }
    return ref.current;
  };

  return { ...result, source, telemetry };
}

/** Sahte saati ilerletir ve React guncellemelerini bekler. */
export async function advance(ms: number) {
  await act(async () => {
    await jest.advanceTimersByTimeAsync(ms);
  });
}

/** Context fonksiyonunu act icinde calistirir (connect, sendCommand vb.). */
export async function actAsync(fn: () => Promise<void> | void) {
  await act(async () => {
    await fn();
  });
}
