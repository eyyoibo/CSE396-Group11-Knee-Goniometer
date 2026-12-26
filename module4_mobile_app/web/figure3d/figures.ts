/**
 * @file figures.ts
 * @brief The figures of the 3D page: what the app sends, where they stand, soft changes.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

/** One figure as the app sends it. */
export interface FigureMessage {
  /** Values of kg_side_angles_t: trunk, head, then left and right of each joint. */
  angles: number[];
  /** Leg nearer to the viewer: 0 left, 1 right. */
  nearSide: number;
  /** Seen from the front instead of from this side. */
  fromFront: boolean;
  sitting: boolean;
  /** Angles written at the knees, left and right; null = none. */
  labels: (number | null)[];
  /** A second lower leg at the knee angle of the camera. */
  cameraLeg: { side: number; knee: number } | null;
  /** Above the figure, for example "Copy this". */
  title: string;
  /** Why the figure does not move; at the bottom. */
  message: string;
}

export interface Box {
  x: number;
  y: number;
  width: number;
  height: number;
}

/** Room a person needs, metres; from it the figures choose to stand side by side or below each other. */
const PERSON = { width: 1.25, height: 1.95 };

/** Divides the page among the figures so that they are as large as possible. */
export function placeFigures(count: number, width: number, height: number): Box[] {
  const size = (columns: number) => {
    const rows = Math.ceil(count / columns);
    return Math.min(width / columns / PERSON.width, height / rows / PERSON.height);
  };
  const columns = size(count) >= size(1) ? count : 1;
  const rows = Math.ceil(count / columns);
  const [w, h] = [width / columns, height / rows];
  return Array.from({ length: count }, (_, i) => ({
    x: (i % columns) * w, y: Math.floor(i / columns) * h, width: w, height: h,
  }));
}

/** 0 to 1 with a soft start and end, like QEasingCurve::InOutSine. */
export const eased = (part: number) => 0.5 - 0.5 * Math.cos(Math.PI * Math.min(Math.max(part, 0), 1));

/** A change that takes `ms`; it is at its end while it does not run. */
export class Change {
  private start = Number.NEGATIVE_INFINITY;

  private from = 0;

  constructor(private readonly ms: number) {}

  /** Starts at the part `from` of the way. */
  begin(now: number, from = 0): void {
    this.start = now;
    this.from = from;
  }

  running(now: number): boolean {
    return now - this.start < this.ms;
  }

  at(now: number): number {
    return this.running(now) ? this.from + (1 - this.from) * eased((now - this.start) / this.ms) : 1;
  }
}

/** Limits of the picture's resolution, from sharp to fast. */
const RATIOS = [2, 1.5, 1];
const MEASURED = 30;
const TOO_LATE_MS = 40;

/** Lowers the resolution on a phone that cannot draw as fast as the poses come. */
export class Resolution {
  private step = 0;

  private waits: number[] = [];

  /** `wait` is the time from asking for a picture until it could be drawn. */
  add(wait: number): void {
    this.waits.push(wait);
    if (this.waits.length === MEASURED) {
      // The middle one: a single break, for example a turned phone, does not count.
      const middle = this.waits.sort((a, b) => a - b)[MEASURED / 2];
      this.waits = [];
      if (middle > TOO_LATE_MS && this.step < RATIOS.length - 1) {
        this.step += 1;
      }
    }
  }

  ratio(screen: number): number {
    return Math.min(screen, RATIOS[this.step]);
  }
}

const isNumber = (x: unknown): x is number => typeof x === 'number' && Number.isFinite(x);

/** The figures of a message; null if it is none. A number that is missing becomes 0 or "none". */
export function readFigures(message: unknown): FigureMessage[] | null {
  const list = (message as { type?: unknown; figures?: unknown } | null);
  if (typeof list !== 'object' || list === null || list.type !== 'figures' || !Array.isArray(list.figures)) {
    return null;
  }
  return list.figures.slice(0, 2).map((raw: Partial<FigureMessage>) => ({
    angles: Array.from({ length: 14 }, (_, i) => (isNumber(raw.angles?.[i]) ? raw.angles[i] : 0)),
    nearSide: raw.nearSide === 0 ? 0 : 1,
    fromFront: raw.fromFront === true,
    sitting: raw.sitting === true,
    labels: [0, 1].map((side) => (isNumber(raw.labels?.[side]) ? raw.labels[side] : null)),
    cameraLeg: raw.cameraLeg && isNumber(raw.cameraLeg.knee)
      ? { side: raw.cameraLeg.side === 0 ? 0 : 1, knee: raw.cameraLeg.knee } : null,
    title: typeof raw.title === 'string' ? raw.title : '',
    message: typeof raw.message === 'string' ? raw.message : '',
  }));
}
