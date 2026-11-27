/**
 * @file DashboardScreen.test.tsx
 * @brief Dashboard'un sahte ESP32'den gelen canli veriyi gostermesi.
 *
 * TelemetryProvider + MockEsp32Source birlikte calistirilir; sahte
 * zamanlayicilarla saat ileri sarilip ekrandaki degerler kontrol edilir.
 */

import { act, render, screen } from '@testing-library/react-native';
import React from 'react';

import { MockEsp32Source } from '../../data/MockEsp32Source';
import { TelemetryProvider, useTelemetry } from '../../state/TelemetryContext';
import { DashboardScreen } from '../DashboardScreen';

/** Gurultusuz, kayipsiz ve aninda baglanan sahte cihaz. */
function quietSource() {
  return new MockEsp32Source({ connectDelayMs: 0, random: () => 0.5 });
}

async function advance(ms: number) {
  await act(async () => {
    await jest.advanceTimersByTimeAsync(ms);
  });
}

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
});

afterEach(() => {
  jest.useRealTimers();
});

describe('DashboardScreen', () => {
  it('veri gelmeden once yer tutucu gosterir', async () => {
    await render(
      <TelemetryProvider source={quietSource()}>
        <DashboardScreen />
      </TelemetryProvider>,
    );
    expect(screen.getByText('Sol Diz')).toBeTruthy();
    expect(screen.getByText('Sag Diz')).toBeTruthy();
    expect(screen.getAllByText('--.-°')).toHaveLength(2);
    expect(screen.getByText('Veri Hizi: 0 Hz (Hedef: 50 Hz)')).toBeTruthy();
  });

  it('autoStart ile akis baslar; acilar, hiz ve ROM ekrana gelir', async () => {
    await render(
      <TelemetryProvider source={quietSource()} autoStart>
        <DashboardScreen />
      </TelemetryProvider>,
    );
    // Hareket profili: 4 s periyot, 2. saniyede ~100° en derin nokta.
    await advance(2000);

    expect(screen.queryAllByText('--.-°')).toHaveLength(0);
    // 1 s pencere sinirina denk gelen paket yuzunden olcum 49-50 Hz arasinda oynar.
    expect(screen.getByText(/^Veri Hizi: (49|50) Hz \(Hedef: 50 Hz\)$/)).toBeTruthy();
    expect(screen.getByText('Paket Kaybi: %0.0')).toBeTruthy();

    const label = screen.getByLabelText(/^Sol Diz: [\d.]+ derece$/).props.accessibilityLabel as string;
    const leftAngle = Number(label.match(/([\d.]+) derece/)?.[1]);
    expect(leftAngle).toBeGreaterThan(95);
    expect(leftAngle).toBeLessThanOrEqual(100.5);
  });

  it('Araligi Sifirla, min/maks degerlerini temizler', async () => {
    let resetRange: () => void = () => {};
    const Probe = () => {
      ({ resetRange } = useTelemetry());
      return null;
    };
    await render(
      <TelemetryProvider source={quietSource()} autoStart>
        <DashboardScreen />
        <Probe />
      </TelemetryProvider>,
    );
    await advance(1000);
    expect(screen.queryAllByText('--')).toHaveLength(0);

    await act(async () => {
      resetRange();
    });
    // 3 satir (Min, Maks, ROM) x 2 bacak bos gorunur.
    expect(screen.getAllByText('--')).toHaveLength(6);
  });
});

describe('useTelemetry', () => {
  it('provider disinda kullanilirsa anlasilir hata verir', async () => {
    const spy = jest.spyOn(console, 'error').mockImplementation(() => {});
    await expect(render(<DashboardScreen />)).rejects.toThrow('TelemetryProvider');
    spy.mockRestore();
  });
});
