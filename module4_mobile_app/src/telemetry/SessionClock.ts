/**
 * @file SessionClock.ts
 * @brief Duraklatilabilen seans kronometresi (saf mantik).
 *
 * 'S' ile calisir, 'P' ile durur, tekrar 'S' ile kaldigi yerden devam eder.
 * Yeni baglantida sifirlanir. Zaman disaridan verilir; boylece testlerde
 * gercek saate ihtiyac kalmaz.
 */

export class SessionClock {
  /** Onceki calisma dilimlerinin toplami (ms). */
  private accumulatedMs = 0;

  /** Su anki calisma diliminin baslangici; duruyorsa null. */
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
