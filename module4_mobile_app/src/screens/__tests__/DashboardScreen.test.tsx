/**
 * @file DashboardScreen.test.tsx
 * @brief Dashboard'un sahte ESP32'den gelen canli veriyi gostermesi.
 *
 * TelemetryProvider + MockEsp32Source birlikte calistirilir; sahte
 * zamanlayicilarla saat ileri sarilip ekrandaki degerler kontrol edilir.
 */

import { render, screen } from '@testing-library/react-native';
import React from 'react';

import { actAsync, advance, renderWithTelemetry } from '../../testing/renderWithTelemetry';
import { DashboardScreen } from '../DashboardScreen';

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
});

afterEach(() => {
  jest.useRealTimers();
});

describe('DashboardScreen', () => {
  it('bagli degilken yer tutucu ve yonlendirme gosterir', async () => {
    await renderWithTelemetry(<DashboardScreen />);
    expect(screen.getByText('Sol Diz')).toBeTruthy();
    expect(screen.getByText('Sag Diz')).toBeTruthy();
    expect(screen.getAllByText('--.-°')).toHaveLength(2);
    expect(screen.getByText('Veri Hizi: 0 Hz (Hedef: 50 Hz)')).toBeTruthy();
    expect(screen.getByText(/Cihaz bagli degil/)).toBeTruthy();
  });

  it('bagli ama akis kapaliyken [S] icin yonlendirir', async () => {
    const { telemetry } = await renderWithTelemetry(<DashboardScreen />);
    await actAsync(() => telemetry().connect());
    expect(screen.getByText(/Akis duraklatildi/)).toBeTruthy();
  });

  it('S sonrasi acilar, hiz ve kayip ekrana gelir', async () => {
    const { telemetry } = await renderWithTelemetry(<DashboardScreen />);
    await actAsync(() => telemetry().connect());
    await actAsync(() => telemetry().sendCommand('S'));
    // Hareket profili: 4 s periyot, 2. saniyede ~100° en derin nokta.
    await advance(2000);

    expect(screen.queryByText(/Akis duraklatildi|Cihaz bagli degil/)).toBeNull();
    expect(screen.queryAllByText('--.-°')).toHaveLength(0);
    // 1 s pencere sinirina denk gelen paket yuzunden olcum 49-50 Hz arasinda oynar.
    expect(screen.getByText(/^Veri Hizi: (49|50) Hz \(Hedef: 50 Hz\)$/)).toBeTruthy();
    expect(screen.getByText('Paket Kaybi: %0.0')).toBeTruthy();
    expect(telemetry().metrics.leftAngle).toBeGreaterThan(95);
    expect(telemetry().metrics.leftAngle).toBeLessThanOrEqual(100.5);
  });

  it('Araligi Sifirla, min/maks degerlerini temizler', async () => {
    const { telemetry } = await renderWithTelemetry(<DashboardScreen />);
    await actAsync(() => telemetry().connect());
    await actAsync(() => telemetry().sendCommand('S'));
    await advance(1000);
    expect(screen.queryAllByText('--')).toHaveLength(0);

    await actAsync(() => telemetry().resetRange());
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
