/**
 * @file ControlScreen.test.tsx
 * @brief Kontrol ekrani: baglanti, Z/S/P komutlari ve seans suresi.
 *
 * Dugmelere basilir; sahte ESP32'nin gercekten akisa baslayip durdugu,
 * Z ile sifirlandigi ve kronometrenin dogru saydigi kontrol edilir.
 */

import { fireEvent, screen } from '@testing-library/react-native';
import React from 'react';
import { Alert, AlertButton } from 'react-native';

import { actAsync, advance, renderWithTelemetry } from '../../testing/renderWithTelemetry';
import { ControlScreen } from '../ControlScreen';

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
});

afterEach(() => {
  jest.useRealTimers();
  jest.restoreAllMocks();
});

async function press(text: string) {
  await actAsync(() => {
    fireEvent.press(screen.getByText(text));
  });
}

function isDisabled(text: string): boolean {
  // Dugme metninden en yakin erisilebilir (dokunulabilir) ataya cik.
  let node = screen.getByText(text).parent;
  while (node && node.props.accessibilityRole !== 'button') {
    node = node.parent;
  }
  return Boolean(node?.props.accessibilityState?.disabled);
}

async function connectAndStart() {
  await press('Baglan');
  await press('[S] OLCUMU BASLAT');
}

describe('ControlScreen', () => {
  it('bagli degilken komut dugmeleri pasiftir', async () => {
    await renderWithTelemetry(<ControlScreen />);
    expect(screen.getByText('BAGLI DEGIL')).toBeTruthy();
    expect(isDisabled('[Z] SIFIR KALIBRASYONU')).toBe(true);
    expect(isDisabled('[S] OLCUMU BASLAT')).toBe(true);
    expect(isDisabled('[P] OLCUMU DURAKLAT')).toBe(true);
  });

  it('Baglan sonrasi S aktif, P pasif olur', async () => {
    const { telemetry } = await renderWithTelemetry(<ControlScreen />);
    await press('Baglan');
    expect(telemetry().connectionState).toBe('CONNECTED');
    expect(screen.getByText('BEKLEMEDE')).toBeTruthy();
    expect(screen.getByText('Baglantiyi Kes')).toBeTruthy();
    expect(isDisabled('[S] OLCUMU BASLAT')).toBe(false);
    expect(isDisabled('[P] OLCUMU DURAKLAT')).toBe(true);
  });

  it('S akisi baslatir ve sure sayar; P durdurur, S kaldigi yerden devam eder', async () => {
    const { telemetry, source } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    expect(source.isStreaming()).toBe(true);
    expect(screen.getByText('AKIS AKTIF (50 Hz)')).toBeTruthy();

    await advance(3000);
    expect(screen.getByText('00:03')).toBeTruthy();
    expect(telemetry().metrics.receivedPackets).toBeGreaterThanOrEqual(149);

    await press('[P] OLCUMU DURAKLAT');
    expect(source.isStreaming()).toBe(false);
    await advance(5000);
    expect(screen.getByText('00:03')).toBeTruthy();

    await press('[S] OLCUMU BASLAT');
    await advance(2000);
    expect(screen.getByText('00:05')).toBeTruthy();
  });

  it('Z onay ister; Iptal hicbir sey yapmaz, Sifirla aciyi sifirlar', async () => {
    const alertSpy = jest.spyOn(Alert, 'alert');
    const { telemetry } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    await advance(2000); // ~100° en derin nokta
    expect(telemetry().metrics.leftAngle).toBeGreaterThan(90);

    const buttonsOf = (call: number) => alertSpy.mock.calls[call][2] as AlertButton[];

    await press('[Z] SIFIR KALIBRASYONU');
    expect(alertSpy).toHaveBeenCalledTimes(1);
    expect(buttonsOf(0).map((b) => b.text)).toEqual(['Iptal', 'Sifirla']);

    // Sifirla: o anki durus 0° olur, sonraki paketler 0 civarinda gelir.
    await press('[Z] SIFIR KALIBRASYONU');
    await actAsync(() => buttonsOf(1)[1].onPress?.());
    await advance(100);
    expect(Math.abs(telemetry().metrics.leftAngle)).toBeLessThan(1);
    // Z eski min/maks araligini da temizler.
    expect(telemetry().metrics.leftRange!.max).toBeLessThan(1);
  });

  it('Baglantiyi Kes akisi ve kronometreyi durdurur; yeni baglanti sureyi sifirlar', async () => {
    const { source } = await renderWithTelemetry(<ControlScreen />);
    await connectAndStart();
    await advance(4000);
    await press('Baglantiyi Kes');
    expect(source.getState()).toBe('DISCONNECTED');
    expect(screen.getByText('BAGLI DEGIL')).toBeTruthy();
    expect(screen.getByText('00:04')).toBeTruthy();

    await press('Baglan');
    await advance(100);
    expect(screen.getByText('00:00')).toBeTruthy();
  });

  it('komut yazilamazsa kullaniciya hata gosterir', async () => {
    const alertSpy = jest.spyOn(Alert, 'alert');
    const { source } = await renderWithTelemetry(<ControlScreen />);
    await press('Baglan');
    jest.spyOn(source, 'write').mockRejectedValueOnce(new Error('Soket kapali'));

    await press('[S] OLCUMU BASLAT');
    expect(alertSpy).toHaveBeenCalledWith('Komut gonderilemedi (S)', 'Soket kapali');
    expect(screen.getByText('BEKLEMEDE')).toBeTruthy();
  });
});
