/**
 * @file TelemetryContext.test.tsx
 * @brief Session handling across an automatic reconnect.
 *
 * A controllable fake data source lets the test drop and restore the link
 * and check that the session continues and the stream restarts.
 */

import { act, render } from '@testing-library/react-native';
import React from 'react';

import { ConnectionState, DataSource } from '../../data/DataSource';
import { encodePacket } from '../../protocol/packet';
import { MemorySessionStore } from '../../storage/SessionStore';
import { MemorySettingsStore } from '../../storage/SettingsStore';
import { Emitter } from '../../utils/Emitter';
import { TelemetryContextValue, TelemetryProvider, useTelemetry } from '../TelemetryContext';

class ControllableSource implements DataSource {
  readonly kind = 'bluetooth' as const;

  state: ConnectionState = 'DISCONNECTED';

  readonly write = jest.fn(async (bytes: Uint8Array) => {
    void bytes;
  });

  private readonly data = new Emitter<Uint8Array>();

  private readonly states = new Emitter<ConnectionState>();

  getState() {
    return this.state;
  }

  async connect() {
    this.setState('CONNECTING');
    this.setState('CONNECTED');
  }

  async disconnect() {
    this.setState('DISCONNECTED');
  }

  onData(listener: (chunk: Uint8Array) => void) {
    return this.data.subscribe(listener);
  }

  onStateChange(listener: (state: ConnectionState) => void) {
    return this.states.subscribe(listener);
  }

  emit(bytes: Uint8Array) {
    this.data.emit(bytes);
  }

  /** What was written since the last call. */
  written(): string[] {
    const lines = this.write.mock.calls.map(([bytes]) => String.fromCharCode(...bytes));
    this.write.mockClear();
    return lines;
  }

  setState(state: ConnectionState) {
    this.state = state;
    this.states.emit(state);
  }
}

const S = [0x53];
/** The board may still have other settings from before. */
const SETTINGS = /^[FGDCR][-+\d]/;

async function setup() {
  const source = new ControllableSource();
  const store = new MemorySessionStore();
  const ref: { current: TelemetryContextValue | null } = { current: null };
  const Probe = () => {
    ref.current = useTelemetry();
    return null;
  };
  await render(
    <TelemetryProvider
      source={source}
      sessionStore={store}
      settingsStore={new MemorySettingsStore()}
    >
      <Probe />
    </TelemetryProvider>,
  );
  const ctx = () => ref.current!;
  const run = async (fn: () => unknown) => {
    await act(async () => {
      await fn();
    });
  };
  let seq = 0;
  /** One packet with both knees at `angle`. */
  const send = (angle: number) => run(() => {
    seq += 1;
    source.emit(encodePacket({
      sequenceNumber: seq, timestampMs: seq * 20, leftCount: angle * 10, rightCount: angle * 10, leftAngle: angle, rightAngle: angle,
    }));
  });
  const wait = (ms: number) => run(() => jest.advanceTimersByTimeAsync(ms));
  return { source, store, ctx, run, send, wait };
}

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
});

afterEach(() => {
  jest.useRealTimers();
});

describe('angles that are not measured any more', () => {
  it('keeps the last angles while paused, but not when the board falls silent or is gone', async () => {
    const { source, ctx, run, send, wait } = await setup();
    await run(() => ctx().connect());
    await run(() => ctx().sendCommand('S'));
    expect(ctx().metrics.silent).toBe(false); // it has just been asked to send
    await send(40);
    await wait(300);
    expect(ctx().metrics.leftAngle).toBe(40);

    await wait(400);
    expect(ctx().metrics).toMatchObject({ silent: true, leftAngle: Number.NaN, rightAngle: Number.NaN, leftCount: Number.NaN });
    expect(ctx().metrics.leftRange).toEqual({ min: 40, max: 40 }); // this was measured
    await send(41);
    await wait(200);
    expect(ctx().metrics).toMatchObject({ silent: false, leftAngle: 41 });

    await run(() => ctx().sendCommand('P'));
    await wait(5000);
    expect(ctx().metrics).toMatchObject({ silent: false, leftAngle: 41 });

    await run(() => source.setState('RECONNECTING'));
    await wait(200);
    expect(ctx().metrics.leftAngle).toBeNaN();
    await run(() => source.setState('DISCONNECTED'));
    await wait(200);
    expect(ctx().metrics).toMatchObject({ silent: false, leftAngle: Number.NaN, rightVelocity: Number.NaN });
  });
});

describe('a recording and the end of the connection', () => {
  it('says that the recording waits, goes on, and is saved at the end', async () => {
    const { source, store, ctx, run, send, wait } = await setup();
    await run(() => ctx().connect());
    await run(() => ctx().startRecording());
    await send(10);
    await run(() => source.setState('RECONNECTING'));
    expect(ctx().isRecording).toBe(true);
    expect(ctx().deviceNotice?.text).toBe('The connection is lost. The recording waits and goes on when the board is back.');
    await run(() => source.setState('CONNECTED'));
    expect(ctx().deviceNotice?.text).toMatch(/^The board is back and the recording goes on/);
    await send(20);
    await run(() => source.setState('RECONNECTING'));
    await run(() => source.setState('DISCONNECTED'));
    await wait(0);
    expect(ctx().isRecording).toBe(false);
    expect(ctx().deviceNotice?.text).toBe('The connection ended, so the recording was ended. It is saved in History.');
    expect((await store.list()).map((s) => s.sampleCount)).toEqual([2]);
  });

  it('says so when there was nothing to save', async () => {
    const { store, ctx, run, wait } = await setup();
    await run(() => ctx().connect());
    await run(() => ctx().startRecording());
    await run(() => ctx().disconnect());
    await wait(0);
    expect(ctx().deviceNotice?.text).toMatch(/It had no values yet, so nothing is saved\.$/);
    expect(await store.list()).toEqual([]);
  });

  it('shows why the recording could not be saved', async () => {
    const { store, ctx, run, send, wait } = await setup();
    jest.spyOn(store, 'save').mockRejectedValue(new Error('The storage is full.'));
    await run(() => ctx().connect());
    await run(() => ctx().startRecording());
    await send(10);
    await run(() => ctx().disconnect());
    await wait(0);
    expect(ctx().saveError).toBe('The storage is full.');
    expect(ctx().deviceNotice).toBeNull();
  });

  it('says so when the board does not send again', async () => {
    const { source, ctx, run } = await setup();
    await run(() => ctx().connect());
    await run(() => ctx().sendCommand('S'));
    await run(() => source.setState('RECONNECTING'));
    source.write.mockRejectedValueOnce(new Error('closed'));
    await run(() => source.setState('CONNECTED'));
    expect(ctx().isStreaming).toBe(false);
    expect(ctx().deviceNotice?.text).toMatch(/Press Start\.$/);
  });
});

describe('TelemetryProvider reconnect handling', () => {
  it('keeps the session and restarts the stream after a reconnect', async () => {
    const { source, ctx, run } = await setup();
    await run(() => ctx().connect());
    await run(() => ctx().sendCommand('S'));
    await run(() => jest.advanceTimersByTimeAsync(3000));

    await run(() => source.setState('RECONNECTING'));
    expect(ctx().isStreaming).toBe(false);
    await run(() => jest.advanceTimersByTimeAsync(2000)); // offline time is not counted

    source.write.mockClear();
    await run(() => source.setState('CONNECTED'));
    expect(Array.from(source.write.mock.calls[0][0])).toEqual(S);
    expect(ctx().isStreaming).toBe(true);

    await run(() => jest.advanceTimersByTimeAsync(1000));
    expect(ctx().sessionElapsedMs).toBe(4000);
  });

  it('does not start a stream that was paused before the drop', async () => {
    const { source, ctx, run } = await setup();
    await run(() => ctx().connect());

    await run(() => source.setState('RECONNECTING'));
    source.write.mockClear();
    await run(() => source.setState('CONNECTED'));
    expect(source.write).not.toHaveBeenCalled();
    expect(ctx().isStreaming).toBe(false);
  });

  it('forgets the pending restart if reconnecting fails', async () => {
    const { source, ctx, run } = await setup();
    await run(() => ctx().connect());
    await run(() => ctx().sendCommand('S'));
    await run(() => source.setState('RECONNECTING'));
    await run(() => source.setState('DISCONNECTED'));

    source.write.mockClear();
    await run(() => ctx().connect());
    const written = source.written();
    expect(written).toHaveLength(5);
    written.forEach((line) => expect(line).toMatch(SETTINGS)); // no 'S'
    expect(ctx().sessionElapsedMs).toBe(0); // a manual connect starts a new session
  });

  it('notices that the board was switched off meanwhile: zero and settings are gone', async () => {
    const { source, ctx, run } = await setup();
    await run(() => ctx().connect());
    let seq = 0;
    const packet = (timestampMs: number, count: number) => {
      seq += 1;
      source.emit(encodePacket({
        sequenceNumber: seq, timestampMs, leftCount: count, rightCount: count, leftAngle: count * 0.15, rightAngle: count * 0.15,
      }));
    };
    await run(() => ctx().toggleZero());
    for (let i = 0; i <= 11; i += 1) {
      await run(() => jest.advanceTimersByTimeAsync(100));
      await run(() => packet(60_000 + i * 100, source.write.mock.calls.some(([b]) => b[0] === 0x5a) ? 0 : 200));
    }
    expect(ctx().zeroSetAt).not.toBeNull();

    source.written();
    await run(() => source.setState('RECONNECTING'));
    await run(() => source.setState('CONNECTED'));
    await run(() => packet(65_000, 0)); // it was only out of reach
    expect(ctx().zeroSetAt).not.toBeNull();
    expect(source.written()).toEqual(['S']);

    await run(() => source.setState('RECONNECTING'));
    await run(() => source.setState('CONNECTED'));
    await run(() => packet(800, 200));
    expect(ctx().zeroSetAt).toBeNull();
    expect(ctx().deviceNotice?.text).toMatch(/^The board was switched off, so its zero is lost/);
    expect(source.written().filter((line) => SETTINGS.test(line))).toHaveLength(5);
  });
});
