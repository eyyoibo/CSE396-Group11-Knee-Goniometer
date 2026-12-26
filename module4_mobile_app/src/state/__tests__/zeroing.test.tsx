/**
 * @file zeroing.test.tsx
 * @brief The zero is only set while both knees keep still, and the app says what happened.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React from 'react';

import { ZERO_NOTICE } from '../../telemetry/Zeroing';
import { actAsync, advance, renderWithMotion } from '../../testing/renderWithTelemetry';

const Z = 0x5a;

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(new Date(2026, 11, 7, 10, 0, 0));
});

afterEach(() => {
  jest.useRealTimers();
});

async function connected(options = {}) {
  const r = await renderWithMotion(<></>, options);
  const write = jest.spyOn(r.source, 'write');
  await actAsync(() => r.telemetry().connect());
  await actAsync(() => r.telemetry().sendCommand('S'));
  return { ...r, sentZero: () => write.mock.calls.some(([bytes]) => bytes[0] === Z), write };
}

it('waits for the end of the squat, sets the zero and forgets the angles from before', async () => {
  const r = await connected();
  await actAsync(() => r.motion().setSource('simulated'));
  await advance(1500); // in the middle of a squat
  expect(r.telemetry().metrics.leftAngle).toBeGreaterThan(60);
  await actAsync(() => r.telemetry().toggleZero());
  await advance(1500);
  expect(r.sentZero()).toBe(false);
  expect(r.telemetry()).toMatchObject({ isZeroing: true, deviceNotice: ZERO_NOTICE.waiting });

  for (let i = 0; i < 25 && r.telemetry().isZeroing; i += 1) {
    await advance(100);
  }
  expect(r.sentZero()).toBe(true);
  expect(r.telemetry()).toMatchObject({ isZeroing: false, deviceNotice: ZERO_NOTICE.done });
  expect(r.telemetry().zeroSetAt).toBeGreaterThan(new Date(2026, 11, 7, 10, 0, 3).getTime());
  const { metrics, series } = r.telemetry();
  expect(Math.abs(metrics.leftAngle)).toBeLessThan(1);
  expect(metrics.leftRange?.max).toBeLessThan(10);
  expect(series.get('leftAngle').window(0, Date.now()).every((p) => p.v < 10)).toBe(true);
  expect(r.motion().sessionPairs().encoder.every((v) => v < 10)).toBe(true);

  await advance(2000); // the person goes on
  expect(r.telemetry().metrics.leftAngle).toBeGreaterThan(60);
});

it('changes nothing when a knee does not keep still', async () => {
  const r = await connected();
  r.source.setStanding = () => {};
  await actAsync(() => r.telemetry().toggleZero());
  await advance(10_500);
  expect(r.sentZero()).toBe(false);
  expect(r.telemetry()).toMatchObject({ isZeroing: false, zeroSetAt: null, deviceNotice: ZERO_NOTICE.moved });
});

it('changes nothing without packets', async () => {
  const r = await connected({ packetLossRate: 1 });
  await actAsync(() => r.telemetry().toggleZero());
  await advance(10_500);
  expect(r.sentZero()).toBe(false);
  expect(r.telemetry()).toMatchObject({ zeroSetAt: null, deviceNotice: ZERO_NOTICE.noData });
});

it('says so when the board does not take the command', async () => {
  const r = await connected();
  await actAsync(() => r.source.setManualKnee(30));
  r.write.mockResolvedValue(undefined);
  const release = jest.spyOn(r.source, 'setManualKnee').mockImplementation(() => {}); // the knee stays bent
  await actAsync(() => r.telemetry().toggleZero());
  await advance(4000);
  release.mockRestore();
  expect(r.sentZero()).toBe(true);
  expect(r.telemetry()).toMatchObject({ isZeroing: false, zeroSetAt: null, deviceNotice: ZERO_NOTICE.refused });
});

it('allows no recording while zeroing and no zero while recording', async () => {
  const r = await connected();
  await actAsync(() => r.telemetry().toggleZero());
  await actAsync(() => r.telemetry().startRecording());
  expect(r.telemetry().isRecording).toBe(false);
  await advance(6000);
  await actAsync(() => r.telemetry().startRecording());
  expect(r.telemetry().isRecording).toBe(true);
  await actAsync(() => r.telemetry().toggleZero());
  expect(r.telemetry().isZeroing).toBe(false);
});

it('forgets the zero with new settings and with the connection', async () => {
  const r = await connected();
  await actAsync(() => r.telemetry().toggleZero());
  await advance(6000);
  expect(r.telemetry().zeroSetAt).not.toBeNull();
  await actAsync(() => r.telemetry().applyDeviceSettings({ ...r.telemetry().deviceSettings, ratio: 2 }));
  expect(r.telemetry().zeroSetAt).toBeNull();

  await actAsync(() => r.telemetry().toggleZero());
  await actAsync(() => r.telemetry().disconnect());
  expect(r.telemetry()).toMatchObject({ isZeroing: false, zeroSetAt: null });
  expect(r.telemetry().deviceNotice?.text).toMatch(/because the connection ended/);
});
