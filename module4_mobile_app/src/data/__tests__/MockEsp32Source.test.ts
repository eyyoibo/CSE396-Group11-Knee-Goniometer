/**
 * @file MockEsp32Source.test.ts
 * @brief Sahte ESP32 + TelemetryClient uctan uca testleri.
 *
 * Jest'in sahte zamanlayicilari ile saat ileri sarilir; boylece 50 Hz akis,
 * Z/S/P komutlari ve paket kaybi kesin olarak dogrulanir.
 */

import { TelemetryData } from '../../protocol/packet';
import { MockEsp32Options, MockEsp32Source } from '../MockEsp32Source';
import { TelemetryClient } from '../TelemetryClient';

/** Tekrarlanabilir sonuc icin basit tohumlu rastgele sayi ureteci. */
function seededRandom(seed: number): () => number {
  let state = seed;
  return () => {
    state = (state * 1664525 + 1013904223) % 4294967296;
    return state / 4294967296;
  };
}

/** Gurultusuz (0.5 -> gurultu 0) ve kayipsiz kurulum. */
function setup(options: MockEsp32Options = {}) {
  const source = new MockEsp32Source({ connectDelayMs: 0, random: () => 0.5, ...options });
  const client = new TelemetryClient(source);
  const packets: TelemetryData[] = [];
  client.onPacket((p) => packets.push(p));
  return { source, client, packets };
}

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
});

afterEach(() => {
  jest.useRealTimers();
});

describe('MockEsp32Source + TelemetryClient', () => {
  it('baglanirken CONNECTING, sonra CONNECTED durumuna gecer', async () => {
    const { client } = setup({ connectDelayMs: 300 });
    const states: string[] = [];
    client.onStateChange((s) => states.push(s));

    const connecting = client.connect();
    expect(client.getState()).toBe('CONNECTING');
    await jest.advanceTimersByTimeAsync(300);
    await connecting;

    expect(client.getState()).toBe('CONNECTED');
    expect(states).toEqual(['CONNECTING', 'CONNECTED']);
  });

  it('S komutu gelmeden veri gondermez (firmware IDLE durumu)', async () => {
    const { client, packets } = setup();
    await client.connect();
    jest.advanceTimersByTime(1000);
    expect(packets).toHaveLength(0);
  });

  it('S sonrasi saniyede 50 gecerli paket gonderir', async () => {
    const { client, packets } = setup();
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(1000);

    expect(packets).toHaveLength(50);
    expect(packets.map((p) => p.sequenceNumber)).toEqual([...Array(50).keys()]);
    expect(client.getStats()).toEqual({
      validPackets: 50, crcErrors: 0, discardedBytes: 0, lostPackets: 0,
    });
  });

  it('P komutu akisi durdurur, S yeniden baslatir', async () => {
    const { client, packets } = setup();
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(200);
    await client.sendCommand('P');
    const countAfterPause = packets.length;
    jest.advanceTimersByTime(1000);
    expect(packets).toHaveLength(countAfterPause);

    await client.sendCommand('S');
    jest.advanceTimersByTime(200);
    expect(packets.length).toBeGreaterThan(countAfterPause);
  });

  it('acilar hareket profilini izler (2. saniyede squat en derin noktada)', async () => {
    const { client, packets } = setup();
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(2000);

    const deepest = packets[packets.length - 1];
    expect(deepest.timestampMs).toBe(2000);
    expect(deepest.leftAngle).toBeCloseTo(100, 1);
    // Sag bacak %95 genlikte ve 120 ms gecikmeli
    expect(deepest.rightAngle).toBeGreaterThan(90);
    expect(deepest.rightAngle).toBeLessThan(95.5);
    // Aci, sayim * 0.018 ile tutarli
    expect(deepest.leftAngle).toBeCloseTo(deepest.leftCount * 0.018, 4);
  });

  it('Z komutu mevcut konumu 0 derece referansi yapar', async () => {
    const { client, packets } = setup();
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(2000);
    expect(packets[packets.length - 1].leftAngle).toBeGreaterThan(99);

    await client.sendCommand('Z');
    jest.advanceTimersByTime(20);
    const afterZero = packets[packets.length - 1];
    expect(Math.abs(afterZero.leftAngle)).toBeLessThan(0.5);
    expect(Math.abs(afterZero.rightAngle)).toBeLessThan(1);
  });

  it('kayip paketleri sira numarasindan tespit eder', async () => {
    const { client, packets } = setup({ packetLossRate: 0.1, random: seededRandom(42) });
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(10_000); // 500 paket

    const stats = client.getStats();
    expect(stats.lostPackets).toBeGreaterThan(20);
    expect(stats.lostPackets).toBeLessThan(80);
    // Son paketten sonra kaybolanlar sayilamaz; gerisi tam tutmali.
    const lastSeq = packets[packets.length - 1].sequenceNumber;
    expect(stats.validPackets + stats.lostPackets).toBe(lastSeq + 1);
  });

  it('bozuk paketleri CRC ile atar, akisa devam eder', async () => {
    const { client, packets } = setup({ corruptionRate: 0.2, random: seededRandom(7) });
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(10_000);

    const stats = client.getStats();
    expect(stats.crcErrors).toBeGreaterThan(0);
    expect(packets.length).toBeGreaterThan(350);
    // Gecen her paket artan sirada olmali
    packets.slice(1).forEach((p, i) => {
      expect(p.sequenceNumber).toBeGreaterThan(packets[i].sequenceNumber);
    });
  });

  it('autoStart ile S beklemeden akisa baslar', async () => {
    const { client, packets } = setup({ autoStart: true });
    await client.connect();
    jest.advanceTimersByTime(100);
    expect(packets).toHaveLength(5);
  });

  it('baglanti kesilince akis durur', async () => {
    const { client, packets } = setup({ autoStart: true });
    await client.connect();
    jest.advanceTimersByTime(100);
    await client.disconnect();
    jest.advanceTimersByTime(1000);
    expect(packets).toHaveLength(5);
    expect(client.getState()).toBe('DISCONNECTED');
  });

  it('bagli degilken komut gonderilirse hata verir', async () => {
    const { client } = setup();
    await expect(client.sendCommand('S')).rejects.toThrow('bagli degil');
  });

  it('dispose sonrasi paket yayinlamaz', async () => {
    const { client, packets } = setup({ autoStart: true });
    await client.connect();
    client.dispose();
    jest.advanceTimersByTime(100);
    expect(packets).toHaveLength(0);
  });
});
