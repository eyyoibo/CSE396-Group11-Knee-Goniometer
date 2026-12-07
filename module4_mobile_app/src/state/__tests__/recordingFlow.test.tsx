/**
 * @file recordingFlow.test.tsx
 * @brief Session recording end to end: S starts it, End Session or a
 *        disconnect saves it, the CSV contains the streamed packets.
 */

import React from 'react';
import { View } from 'react-native';

import { actAsync, advance, renderWithTelemetry } from '../../testing/renderWithTelemetry';

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(new Date(2026, 10, 28, 10, 30, 0));
});

afterEach(() => {
  jest.useRealTimers();
});

async function connectedAndStreaming() {
  const rendered = await renderWithTelemetry(<View />);
  await actAsync(() => rendered.telemetry().connect());
  await actAsync(() => rendered.telemetry().sendCommand('S'));
  return rendered;
}

describe('session recording', () => {
  it('does not record before S', async () => {
    const { telemetry } = await renderWithTelemetry(<View />);
    await actAsync(() => telemetry().connect());
    expect(telemetry().isRecording).toBe(false);
  });

  it('S starts a recording that counts the streamed packets', async () => {
    const { telemetry } = await connectedAndStreaming();
    expect(telemetry().isRecording).toBe(true);
    await advance(1000);
    expect(telemetry().recordedSamples).toBeGreaterThanOrEqual(49);
  });

  it('P pauses recording without ending the session', async () => {
    const { telemetry } = await connectedAndStreaming();
    await advance(1000);
    await actAsync(() => telemetry().sendCommand('P'));
    const count = telemetry().recordedSamples;
    await advance(2000);
    expect(telemetry().isRecording).toBe(true);
    expect(telemetry().recordedSamples).toBe(count);

    await actAsync(() => telemetry().sendCommand('S'));
    await advance(1000);
    expect(telemetry().recordedSamples).toBeGreaterThan(count);
  });

  it('End Session stops the stream, saves the CSV and starts a fresh session', async () => {
    const { telemetry, store, source } = await connectedAndStreaming();
    await advance(2000);

    let saved = null as Awaited<ReturnType<ReturnType<typeof telemetry>['endSession']>>;
    await actAsync(async () => {
      saved = await telemetry().endSession();
    });

    expect(source.isStreaming()).toBe(false);
    expect(telemetry().isRecording).toBe(false);
    expect(telemetry().sessionElapsedMs).toBe(0);
    expect(saved).toMatchObject({
      id: 'session_20261128_103000',
      sourceKind: 'mock',
      deviceName: 'Simulation',
      durationMs: 2000,
    });
    expect(saved!.sampleCount).toBeGreaterThanOrEqual(99);
    // Squat profile reaches ~100° at 2 s.
    expect(saved!.left!.max).toBeGreaterThan(95);

    const csv = store.csv(saved!.id)!;
    expect(csv.split('\n')[0]).toBe('timestamp_ms,seq,left_count,right_count,left_angle,right_angle,camera_side,camera_angle,camera_ankle,visibility,valid_flag');
    expect(csv.trim().split('\n')).toHaveLength(saved!.sampleCount + 1);
    expect(telemetry().historyVersion).toBe(1);
  });

  it('a disconnect saves the open recording automatically', async () => {
    const { telemetry, store } = await connectedAndStreaming();
    await advance(1000);
    await actAsync(() => telemetry().disconnect());
    await advance(0);

    const sessions = await store.list();
    expect(sessions).toHaveLength(1);
    expect(sessions[0].sampleCount).toBeGreaterThanOrEqual(49);
    expect(telemetry().isRecording).toBe(false);
  });

  it('an empty session is not saved', async () => {
    const { telemetry, store } = await connectedAndStreaming();
    let saved: unknown = 'not called';
    await actAsync(async () => {
      saved = await telemetry().endSession();
    });
    expect(saved).toBeNull();
    await expect(store.list()).resolves.toEqual([]);
  });
});
