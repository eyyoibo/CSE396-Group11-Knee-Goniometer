/**
 * @file renderWithTelemetry.tsx
 * @brief Helpers for screen tests (not part of the app code).
 *
 * Renders a screen inside TelemetryProvider with a noise-free, loss-free,
 * instantly connecting mock ESP32 and exposes the context to the test.
 * Meant to be used with fake timers (jest.useFakeTimers).
 */

import { act, render } from '@testing-library/react-native';
import React from 'react';

import { MockEsp32Options, MockEsp32Source } from '../data/MockEsp32Source';
import { MotionContextValue, MotionProvider, useMotion } from '../state/MotionContext';
import { TelemetryContextValue, TelemetryProvider, useTelemetry } from '../state/TelemetryContext';
import { AppSettings } from '../settings/settings';
import { MemoryProfileStore } from '../people/ProfileStore';
import { PeopleContextValue, PeopleProvider, usePeople } from '../state/PeopleContext';
import { MemorySessionStore } from '../storage/SessionStore';
import { MemorySettingsStore } from '../storage/SettingsStore';

export async function renderWithTelemetry(
  ui: React.ReactElement,
  options: MockEsp32Options = {},
  initialSettings: Partial<AppSettings> = {},
) {
  const source = new MockEsp32Source({ connectDelayMs: 0, random: () => 0.5, ...options });
  const store = new MemorySessionStore();
  const people = new MemoryProfileStore();
  const settingsStore = new MemorySettingsStore(initialSettings);
  const ref: { current: TelemetryContextValue | null } = { current: null };

  const peopleRef: { current: PeopleContextValue | null } = { current: null };

  const Probe = () => {
    ref.current = useTelemetry();
    peopleRef.current = usePeople();
    return null;
  };

  const result = await render(
    <TelemetryProvider source={source} sessionStore={store} settingsStore={settingsStore}>
      <PeopleProvider store={people}>
        {ui}
        <Probe />
      </PeopleProvider>
    </TelemetryProvider>,
  );

  const telemetry = () => {
    if (ref.current === null) {
      throw new Error('Telemetry context is not ready.');
    }
    return ref.current;
  };

  /** After a test has changed the store behind the app's back. */
  const reloadPeople = () => act(async () => peopleRef.current?.reload());

  // Let the provider finish loading settings.
  await act(async () => {});

  return { ...result, source, store, people, reloadPeople, settingsStore, telemetry };
}

/** Advances the fake clock and waits for React updates. */
export async function advance(ms: number) {
  await act(async () => {
    await jest.advanceTimersByTimeAsync(ms);
  });
}

/** Runs a context function inside act (connect, sendCommand, etc.). */
export async function actAsync(fn: () => Promise<void> | void) {
  await act(async () => {
    await fn();
  });
}

/**
 * Like renderWithTelemetry, with the MotionProvider (camera, comparison and
 * pose feed) around the screen. The simulated camera's noise is zero.
 */
export async function renderWithMotion(
  ui: React.ReactElement,
  options: MockEsp32Options = {},
  initialSettings: Partial<AppSettings> = {},
) {
  const ref: { current: MotionContextValue | null } = { current: null };
  const Probe = () => {
    ref.current = useMotion();
    return null;
  };
  const rendered = await renderWithTelemetry(
    <MotionProvider random={() => 0.5}>
      {ui}
      <Probe />
    </MotionProvider>,
    options,
    initialSettings,
  );
  const motion = () => {
    if (ref.current === null) {
      throw new Error('Motion context is not ready.');
    }
    return ref.current;
  };
  return { ...rendered, motion };
}
