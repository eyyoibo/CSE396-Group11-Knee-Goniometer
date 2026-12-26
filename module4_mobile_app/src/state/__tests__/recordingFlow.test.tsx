/**
 * @file recordingFlow.test.tsx
 * @brief Session recording end to end: Record starts it, Stop or a
 *        disconnect saves it, the CSV contains the streamed packets.
 */

import React from 'react';
import { AppState, AppStateStatus, View } from 'react-native';

import { actAsync, advance, renderWithTelemetry } from '../../testing/renderWithTelemetry';

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(new Date(2026, 10, 28, 10, 30, 0));
});

afterEach(() => {
  jest.useRealTimers();
});

async function recording() {
  const rendered = await renderWithTelemetry(<View />);
  await actAsync(() => rendered.telemetry().connect());
  await actAsync(() => rendered.telemetry().startRecording());
  return rendered;
}

describe('session recording', () => {
  it('streams without recording, and starts the stream for a recording', async () => {
    const { telemetry } = await renderWithTelemetry(<View />);
    await actAsync(() => telemetry().startRecording()); // not connected
    expect(telemetry().isRecording).toBe(false);
    await actAsync(() => telemetry().connect());
    await actAsync(() => telemetry().sendCommand('S'));
    await advance(500);
    expect(telemetry().isRecording).toBe(false);
  });

  it('starts one recording when Record is pressed twice, and none if the connection is gone', async () => {
    const { telemetry, store } = await renderWithTelemetry(<View />);
    await actAsync(() => telemetry().connect());
    await actAsync(async () => {
      const { startRecording } = telemetry();
      await Promise.all([startRecording(), startRecording()]);
    });
    await advance(1000);
    expect(telemetry().recordedSamples).toBeGreaterThanOrEqual(49);
    await actAsync(async () => {
      const { endSession } = telemetry();
      await Promise.all([endSession(), endSession()]);
    });
    expect(await store.list()).toHaveLength(1);

    await actAsync(() => telemetry().sendCommand('P'));
    await actAsync(async () => {
      const { startRecording, disconnect } = telemetry();
      await Promise.all([startRecording(), disconnect()]);
    });
    expect(telemetry().isRecording).toBe(false);
  });

  it('counts the streamed packets', async () => {
    const { telemetry } = await recording();
    expect(telemetry().isStreaming).toBe(true);
    expect(telemetry().isRecording).toBe(true);
    await advance(1000);
    expect(telemetry().recordedSamples).toBeGreaterThanOrEqual(49);
  });

  it('P pauses recording without ending the session', async () => {
    const { telemetry } = await recording();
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

  it('Stop saves the CSV and lets the stream run on', async () => {
    const { telemetry, store, source } = await recording();
    await advance(2000);

    let saved = null as Awaited<ReturnType<ReturnType<typeof telemetry>['endSession']>>;
    await actAsync(async () => {
      saved = await telemetry().endSession();
    });

    expect(source.isStreaming()).toBe(true);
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
    const { telemetry, store } = await recording();
    await advance(1000);
    await actAsync(() => telemetry().disconnect());
    await advance(0);

    const sessions = await store.list();
    expect(sessions).toHaveLength(1);
    expect(sessions[0].sampleCount).toBeGreaterThanOrEqual(49);
    expect(telemetry().isRecording).toBe(false);
  });

  it('the background ends and saves the recording', async () => {
    const listen = AppState.addEventListener as jest.Mock; // a mock of React Native's Jest setup
    listen.mockClear();
    const { telemetry, store } = await recording();
    const goTo = (state: AppStateStatus) => actAsync(() => listen.mock.calls
      .filter(([event]) => event === 'change').forEach(([, listener]) => (listener as (s: AppStateStatus) => void)(state)));
    await advance(1000);
    await goTo('inactive'); // a dialog of the system, for example
    expect(telemetry().isRecording).toBe(true);
    await goTo('background');
    await goTo('active');
    expect(telemetry().isRecording).toBe(false);
    expect((await store.list())[0].sampleCount).toBeGreaterThanOrEqual(49);
    expect(telemetry().deviceNotice?.text).toMatch(/the recording was ended. It is saved in History/);

    await actAsync(() => telemetry().toggleZero());
    await goTo('background');
    expect(telemetry().isZeroing).toBe(false);
  });

  it('an empty session is not saved', async () => {
    const { telemetry, store } = await recording();
    let saved: unknown = 'not called';
    await actAsync(async () => {
      saved = await telemetry().endSession();
    });
    expect(saved).toBeNull();
    await expect(store.list()).resolves.toEqual([]);
  });
});
