/**
 * @file motion.test.tsx
 * @brief Camera pipeline end to end: simulated camera vs encoder, phone camera
 *        messages, the pose feed of the figures and the recorded camera columns.
 */

import { act } from '@testing-library/react-native';
import React from 'react';

import { BodyState, Pose } from '../../../modules/knee-goniometer';
import { BodyUpdate } from '../../figure/BodyTracker';
import { simulatedFrame } from '../../figure/simulatedCamera';
import { LANDMARK_COUNT } from '../../pose/landmarks';
import { actAsync, advance, renderWithMotion } from '../../testing/renderWithTelemetry';

/** The message the camera page posts for a pose (see web/poseCamera.ts). */
function poseMessage(left: number, right: number, t: number) {
  const f = simulatedFrame(left, right, t);
  const lm: number[] = [];
  const wl: number[] = [];
  f.image.forEach((p) => lm.push(p.x, p.y, p.z, p.visibility));
  f.world?.forEach((p) => wl.push(p.x, p.y, p.z));
  return { type: 'pose', t, w: f.width, h: f.height, lm, wl, ms: 12.5 };
}

/** Steady knees: the mock holds both at `angle` (no squat motion, no noise). */
async function streamingAt(angle: number, settings = {}) {
  const r = await renderWithMotion(<></>, {}, settings);
  await actAsync(() => r.telemetry().connect());
  await actAsync(() => r.source.setManualKnee(angle));
  await actAsync(() => r.telemetry().sendCommand('S'));
  await advance(500);
  return r;
}

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(new Date(2026, 11, 7, 10, 0, 0));
});

afterEach(() => {
  jest.useRealTimers();
});

describe('simulated camera', () => {
  it('reads the encoder with a 2° bias, paired at the right time', async () => {
    const r = await streamingAt(60);
    await actAsync(() => r.motion().setSource('simulated'));
    await advance(3000);
    const { latest, window: win, session, fps, encoderNow } = r.motion().snapshot;
    expect(latest?.side).toBe('left');
    expect(latest?.kneeRaw).toBeCloseTo(62, 1); // encoder counts are 0.018° steps
    expect(encoderNow).toBeCloseTo(60, 1);
    expect(r.motion().snapshot.pairedDiff).toBeCloseTo(2, 1);
    expect(win.n).toBeGreaterThan(50);
    expect(win.bias).toBeCloseTo(2, 2);
    expect(win.rmse).toBeCloseTo(2, 2);
    expect(win.validFraction).toBeGreaterThan(0.9);
    expect(session.bias).toBeCloseTo(2, 2);
    expect(session.sd).toBeCloseTo(0, 3);
    expect(fps).toBeGreaterThan(25);
    expect(r.telemetry().series.get('difference').size).toBeGreaterThan(0);

    await actAsync(() => r.motion().resetComparison());
    await advance(300);
    expect(r.motion().snapshot.session.n).toBeLessThan(10);

    await actAsync(() => r.motion().setSource('off'));
    await advance(300);
    expect(r.motion().snapshot.latest).toBeNull();
    expect(r.motion().snapshot.window.n).toBe(0);
  });

  it('measures the leg chosen by the user', async () => {
    const r = await streamingAt(40);
    await actAsync(() => r.motion().updateCamera({ legMode: 'right' }));
    await actAsync(() => r.motion().setSource('simulated'));
    await advance(1000);
    expect(r.motion().snapshot.latest?.side).toBe('right');
    expect(r.telemetry().settings.camera.legMode).toBe('right');
  });

  it('records the camera columns and the session agreement', async () => {
    const r = await streamingAt(45, { subject: 'P01', task: 'squat' });
    await actAsync(() => r.motion().setSource('simulated'));
    await actAsync(() => r.telemetry().startRecording());
    await advance(2000);
    let saved = null as Awaited<ReturnType<ReturnType<typeof r.telemetry>['endSession']>>;
    await act(async () => {
      saved = await r.telemetry().endSession();
    });
    expect(saved?.id).toMatch(/^session_20261207_1000\d\d_P01_squat$/);
    expect(saved?.subject).toBe('P01');
    expect(saved?.camera?.n).toBeGreaterThan(30);
    expect(saved?.camera?.bias).toBeCloseTo(2, 1);
    const rows = await r.store.loadSamples(saved?.id ?? '');
    const withCamera = rows.filter((s) => s.validFlag === 1);
    expect(withCamera.length).toBeGreaterThan(rows.length / 2);
    expect(withCamera[0].cameraSide).toBe('left');
    expect(withCamera[withCamera.length - 1].cameraAngle).toBeCloseTo(47, 0);
  });
});

describe('phone camera messages', () => {
  it('measures the pose the camera page sends and pairs it with the encoder', async () => {
    const r = await streamingAt(70);
    await actAsync(() => r.motion().setSource('phone'));
    expect(r.motion().status.state).toBe('loading');
    await actAsync(() => r.motion().handleCameraMessage({ type: 'status', state: 'ready', message: 'Camera ready' }));
    expect(r.motion().status).toEqual({ state: 'ready', message: 'Camera ready' });
    for (let i = 0; i < 45; i += 1) {
      await actAsync(() => r.motion().handleCameraMessage(poseMessage(73, 20, Date.now() - 40)));
      await advance(33);
    }
    await advance(600);
    const snap = r.motion().snapshot;
    expect(snap.latest?.kneeRaw).toBeCloseTo(73, 3);
    expect(snap.inferenceMs).toBe(12.5);
    expect(snap.session.bias).toBeCloseTo(3, 1);
    expect(snap.noPerson).toBe(false);

    await actAsync(() => r.motion().handleCameraMessage({ type: 'nopose', t: Date.now() }));
    await advance(300);
    expect(r.motion().snapshot.noPerson).toBe(true);
    expect(r.motion().snapshot.latest?.valid).toBe(false);
    expect(r.motion().snapshot.latest?.ankle).toBeNaN();
  });

  it('shows no old angles when the camera stands still', async () => {
    const r = await streamingAt(70);
    const updates: BodyUpdate[] = [];
    await actAsync(() => {
      r.motion().subscribeBody((u) => updates.push(u));
    });
    await actAsync(() => r.motion().setSource('phone'));
    await advance(3000); // the model is loading: this is not standing still
    expect(r.motion().snapshot.stands).toBe(false);
    await actAsync(() => r.motion().handleCameraMessage({ type: 'status', state: 'ready' }));
    const film = async () => {
      for (let i = 0; i < 20; i += 1) {
        await actAsync(() => r.motion().handleCameraMessage(poseMessage(73, 20, Date.now() - 40)));
        await advance(33);
      }
    };
    await film();
    await advance(700);
    expect(r.motion().snapshot).toMatchObject({ stands: false, latest: { side: 'left' } });
    expect(r.motion().snapshot.window.n).toBeGreaterThan(0);

    await advance(1000);
    const { snapshot } = r.motion();
    expect(snapshot).toMatchObject({ stands: true, noPerson: false, fps: 0, pairedDiff: Number.NaN });
    expect(snapshot.latest).toMatchObject({ valid: false, kneeRaw: Number.NaN, kneeSmooth: Number.NaN, ankle: Number.NaN });
    expect(snapshot.encoderNow).toBeCloseTo(70, 0); // the board goes on
    expect(updates[updates.length - 1].note).toBe('The camera sends no pictures.');
    await advance(4500);
    expect(r.motion().snapshot.window.n).toBe(0); // "Last 5 seconds"

    await film();
    await advance(300);
    expect(r.motion().snapshot.stands).toBe(false);
    expect(r.motion().snapshot.latest?.kneeRaw).toBeCloseTo(73, 3);
  });

  it('drops malformed messages and messages that arrive while the camera is off', async () => {
    const r = await streamingAt(10);
    await actAsync(() => r.motion().handleCameraMessage(poseMessage(50, 50, Date.now())));
    await actAsync(() => r.motion().setSource('phone'));
    await actAsync(() => r.motion().handleCameraMessage({ type: 'pose', t: 1, w: 1, h: 1, lm: new Array(LANDMARK_COUNT) }));
    await actAsync(() => r.motion().handleCameraMessage({ type: 'status', state: 'bogus' }));
    await actAsync(() => r.motion().handleCameraMessage({ type: 'unknown' }));
    await advance(300);
    expect(r.motion().snapshot.latest).toBeNull();
    expect(r.motion().status.state).toBe('loading');
  });
});

describe('pose feed of the figures', () => {
  it('follows the camera body and takes the knees from the encoder', async () => {
    const r = await streamingAt(30);
    const updates: BodyUpdate[] = [];
    const last = () => updates[updates.length - 1];
    let off = () => {};
    await actAsync(() => {
      off = r.motion().subscribeBody((u) => updates.push(u));
    });
    expect(updates[0].frame).toBeNull(); // built from the encoders
    expect(updates[0].labels[0]).toBeCloseTo(30, 1);

    await actAsync(() => r.motion().setSource('simulated'));
    await advance(1000);
    expect(last().pose[Pose.state]).toBe(BodyState.tracking);
    expect(last().measuredSide).toBe('left');
    expect(last().labels[0]).toBeCloseTo(30, 1);
    expect(last().cameraKnee[0]).toBeCloseTo(32, 0);

    await actAsync(() => r.motion().updateCamera({ kneesFromEncoder: false }));
    await advance(100);
    expect(last().cameraKnee[0]).toBeNaN();

    const count = updates.length;
    off();
    await advance(500);
    expect(updates.length).toBe(count);
  });
});
