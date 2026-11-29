/**
 * @file SessionClock.ts
 * @brief Pausable session stopwatch (pure logic).
 *
 * Runs on 'S', stops on 'P' and resumes where it left off on the next 'S'.
 * Resets on a new connection. Time is passed in from outside, so tests do
 * not depend on the real clock.
 */

export class SessionClock {
  /** Total of the previous running intervals (ms). */
  private accumulatedMs = 0;

  /** Start of the current running interval; null when stopped. */
  private runningSince: number | null = null;

  get isRunning(): boolean {
    return this.runningSince !== null;
  }

  start(nowMs: number): void {
    if (this.runningSince === null) {
      this.runningSince = nowMs;
    }
  }

  pause(nowMs: number): void {
    if (this.runningSince !== null) {
      this.accumulatedMs += Math.max(0, nowMs - this.runningSince);
      this.runningSince = null;
    }
  }

  reset(): void {
    this.accumulatedMs = 0;
    this.runningSince = null;
  }

  elapsedMs(nowMs: number): number {
    const current = this.runningSince === null ? 0 : Math.max(0, nowMs - this.runningSince);
    return this.accumulatedMs + current;
  }
}
