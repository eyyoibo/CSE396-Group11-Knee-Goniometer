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

  setState(state: ConnectionState) {
    this.state = state;
    this.states.emit(state);
  }
}

const S = [0x53];

async function setup() {
  const source = new ControllableSource();
  const ref: { current: TelemetryContextValue | null } = { current: null };
  const Probe = () => {
    ref.current = useTelemetry();
    return null;
  };
  await render(
    <TelemetryProvider
      source={source}
      sessionStore={new MemorySessionStore()}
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
  return { source, ctx, run };
}

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
});

afterEach(() => {
  jest.useRealTimers();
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
    expect(source.write).not.toHaveBeenCalled();
    expect(ctx().sessionElapsedMs).toBe(0); // a manual connect starts a new session
  });
});
