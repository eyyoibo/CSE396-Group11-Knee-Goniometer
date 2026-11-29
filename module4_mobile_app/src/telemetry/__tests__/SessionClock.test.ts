/**
 * @file SessionClock.test.ts
 * @brief Tests for the session stopwatch and duration formatting.
 */

import { formatDuration } from '../../utils/format';
import { SessionClock } from '../SessionClock';

describe('SessionClock', () => {
  it('is stopped at 0 before starting', () => {
    const clock = new SessionClock();
    expect(clock.isRunning).toBe(false);
    expect(clock.elapsedMs(5000)).toBe(0);
  });

  it('counts while running, stops on pause and adds on resume', () => {
    const clock = new SessionClock();
    clock.start(1000);
    expect(clock.elapsedMs(4000)).toBe(3000);
    clock.pause(4000);
    expect(clock.elapsedMs(10000)).toBe(3000);
    clock.start(10000);
    expect(clock.elapsedMs(12000)).toBe(5000);
  });

  it('repeated start/pause calls do not corrupt the result', () => {
    const clock = new SessionClock();
    clock.start(0);
    clock.start(500); // already running; the start time does not change
    clock.pause(1000);
    clock.pause(2000); // already stopped
    expect(clock.elapsedMs(3000)).toBe(1000);
  });

  it('reset clears everything', () => {
    const clock = new SessionClock();
    clock.start(0);
    clock.reset();
    expect(clock.isRunning).toBe(false);
    expect(clock.elapsedMs(9000)).toBe(0);
  });
});

describe('formatDuration', () => {
  it('formats as HH:MM:SS', () => {
    expect(formatDuration(0)).toBe('00:00:00');
    expect(formatDuration(3999)).toBe('00:00:03');
    expect(formatDuration(65_000)).toBe('00:01:05');
    expect(formatDuration(3_725_000)).toBe('01:02:05');
    expect(formatDuration(100 * 3600 * 1000)).toBe('100:00:00');
  });

  it('formats invalid and negative values as 00:00:00', () => {
    expect(formatDuration(-10)).toBe('00:00:00');
    expect(formatDuration(Number.NaN)).toBe('00:00:00');
  });
});
