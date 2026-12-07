/**
 * @file liveSeries.ts
 * @brief Live-chart samples, kept while the dashboard tab is closed.
 *
 * Measurement starts on the Control tab. The dashboard is not mounted then,
 * so the chart must store points from the first streaming refresh or the
 * line begins at whatever angle is on screen when the tab opens.
 */

import { displayedFlexion } from './legGeometry';

/** How much of the measurement the live chart keeps. */
export const LIVE_WINDOW_MS = 20_000;
/** Ignore a second sample that arrives in the same refresh. */
const MIN_GAP_MS = 90;

export interface LivePoint {
  timestampMs: number;
  left: number;
  right: number;
}

let points: LivePoint[] = [];
const listeners = new Set<() => void>();

const notify = () => {
  listeners.forEach((listener) => listener());
};

export function subscribeLiveSeries(listener: () => void): () => void {
  listeners.add(listener);
  return () => {
    listeners.delete(listener);
  };
}

export function getLiveSeries(): LivePoint[] {
  return points;
}

export function clearLiveSeries(): void {
  if (points.length === 0) {
    return;
  }
  points = [];
  notify();
}

/** Append one sample while streaming. Drop the series when the link is gone. */
export function recordLiveSample(
  leftAngle: number,
  rightAngle: number,
  streaming: boolean,
  connected: boolean,
): void {
  if (!connected) {
    clearLiveSeries();
    return;
  }
  if (!streaming) {
    return;
  }
  if (!Number.isFinite(leftAngle) && !Number.isFinite(rightAngle)) {
    return;
  }
  const now = Date.now();
  if (points.length > 0 && now - points[points.length - 1].timestampMs < MIN_GAP_MS) {
    return;
  }
  const last = points[points.length - 1];
  const next: LivePoint = {
    timestampMs: now,
    left: Number.isFinite(leftAngle) ? displayedFlexion(leftAngle) : (last?.left ?? 0),
    right: Number.isFinite(rightAngle) ? displayedFlexion(rightAngle) : (last?.right ?? 0),
  };
  const cutoff = now - LIVE_WINDOW_MS;
  points = [...points, next].filter((p) => p.timestampMs >= cutoff);
  notify();
}
