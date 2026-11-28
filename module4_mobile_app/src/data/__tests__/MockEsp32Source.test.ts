/**
 * @file MockEsp32Source.test.ts
 * @brief End-to-end tests for the mock ESP32 + TelemetryClient.
 *
 * Jest fake timers advance the clock, so the 50 Hz stream, the Z/S/P
 * commands and packet loss can be verified deterministically.
 */

import { TelemetryData } from '../../protocol/packet';
import { MockEsp32Options, MockEsp32Source } from '../MockEsp32Source';
import { TelemetryClient } from '../TelemetryClient';

/** Simple seeded random number generator for reproducible results. */
function seededRandom(seed: number): () => number {
  let state = seed;
  return () => {
    state = (state * 1664525 + 1013904223) % 4294967296;
    return state / 4294967296;
  };
}

/** Noise-free (0.5 -> zero noise) and loss-free setup. */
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
  it('goes to CONNECTING, then CONNECTED', async () => {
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

  it('sends nothing before the S command (firmware IDLE state)', async () => {
    const { client, packets } = setup();
    await client.connect();
    jest.advanceTimersByTime(1000);
    expect(packets).toHaveLength(0);
  });

  it('sends 50 valid packets per second after S', async () => {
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

  it('P stops the stream and S restarts it', async () => {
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

  it('angles follow the motion profile (deepest squat at 2 s)', async () => {
    const { client, packets } = setup();
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(2000);

    const deepest = packets[packets.length - 1];
    expect(deepest.timestampMs).toBe(2000);
    expect(deepest.leftAngle).toBeCloseTo(100, 1);
    // Right leg at 95% amplitude with a 120 ms lag
    expect(deepest.rightAngle).toBeGreaterThan(90);
    expect(deepest.rightAngle).toBeLessThan(95.5);
    // Angle matches count * 0.018
    expect(deepest.leftAngle).toBeCloseTo(deepest.leftCount * 0.018, 4);
  });

  it('Z sets the current position as the 0 degree reference', async () => {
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

  it('detects lost packets from the sequence number', async () => {
    const { client, packets } = setup({ packetLossRate: 0.1, random: seededRandom(42) });
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(10_000); // 500 packets

    const stats = client.getStats();
    expect(stats.lostPackets).toBeGreaterThan(20);
    expect(stats.lostPackets).toBeLessThan(80);
    // Losses after the last packet cannot be counted; the rest must add up.
    const lastSeq = packets[packets.length - 1].sequenceNumber;
    expect(stats.validPackets + stats.lostPackets).toBe(lastSeq + 1);
  });

  it('drops corrupt packets via CRC and keeps streaming', async () => {
    const { client, packets } = setup({ corruptionRate: 0.2, random: seededRandom(7) });
    await client.connect();
    await client.sendCommand('S');
    jest.advanceTimersByTime(10_000);

    const stats = client.getStats();
    expect(stats.crcErrors).toBeGreaterThan(0);
    expect(packets.length).toBeGreaterThan(350);
    // Every delivered packet must be in increasing order
    packets.slice(1).forEach((p, i) => {
      expect(p.sequenceNumber).toBeGreaterThan(packets[i].sequenceNumber);
    });
  });

  it('with autoStart it streams without waiting for S', async () => {
    const { client, packets } = setup({ autoStart: true });
    await client.connect();
    jest.advanceTimersByTime(100);
    expect(packets).toHaveLength(5);
  });

  it('the stream stops on disconnect', async () => {
    const { client, packets } = setup({ autoStart: true });
    await client.connect();
    jest.advanceTimersByTime(100);
    await client.disconnect();
    jest.advanceTimersByTime(1000);
    expect(packets).toHaveLength(5);
    expect(client.getState()).toBe('DISCONNECTED');
  });

  it('throws when a command is sent while disconnected', async () => {
    const { client } = setup();
    await expect(client.sendCommand('S')).rejects.toThrow('not connected');
  });

  it('emits no packets after dispose', async () => {
    const { client, packets } = setup({ autoStart: true });
    await client.connect();
    client.dispose();
    jest.advanceTimersByTime(100);
    expect(packets).toHaveLength(0);
  });
});
