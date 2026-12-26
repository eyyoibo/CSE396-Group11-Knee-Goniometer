/**
 * @file TryRun.ts
 * @brief One try of a movement: countdown, repetitions, score out of 10.
 *
 * libkg finds and scores the repetitions (kg/movement_score.h). The states and the
 * texts are those of the desktop program (module2_desktop/src/movement/try_page.cpp).
 * No timer of its own: the screen calls update() with the time.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import {
  Advice, Info, Kind, KneeSource, libkg, Live, Match, MOVEMENT_POINTS, MOVEMENT_UNCHECKED_LIMIT, MovementKind,
  newState, PART_COUNT, Phase, Sample, Score, ScoreEvent, SideIndex,
} from '../../modules/knee-goniometer';
import type { Movement } from './movement';
import { adviceText, matchText, partNames, scoreText } from './movementText';
import { emptyTrace, KneeTrace, Sources } from './sample';

export type TryState = 'ready' | 'countdown' | 'running' | 'finished';

const RECENT_MS = 6000;
const NO_DATA_MS = 1000;

export interface TryView {
  state: TryState;
  status: string;
  /** Seconds left of the countdown, otherwise 0. */
  countdown: number;
  /** '' while there is none. */
  score: string;
  caption: string;
  advice: string;
  match: string;
  /** Whether the match is a warning. */
  matchBad: boolean;
  /** 0 to 1 within a repetition. */
  progress: number;
  parts: { name: string; points: string }[];
}

export class TryRun {
  state: TryState = 'ready';
  /** The knees of this repetition, from its beginning. */
  trace: KneeTrace = emptyTrace();
  private readonly scorer = newState(Kind.scorer);
  private readonly live = new Float64Array(Live.values);
  private readonly result = new Float64Array(Score.values);
  private recent: Float64Array[] = [];
  private startsAt = 0;
  private lastSampleAt = 0;
  private measured = false;
  /** Of the last repetition. */
  private score = '';
  private caption = '';
  private advice = '';
  private match: number | null = null;

  constructor(readonly movement: Movement) {}

  start(now: number, countdownS: number): void {
    this.clear();
    this.state = 'countdown';
    this.startsAt = now + countdownS * 1000;
    this.update(now);
  }

  /** Stop ends a running try with its result; before that it goes back. */
  stop(): void {
    if (this.state === 'running') {
      this.finish();
    } else {
      this.clear();
      this.state = 'ready';
    }
  }

  update(now: number): void {
    if (this.state === 'countdown' && now >= this.startsAt) {
      this.state = 'running';
      this.recent = [];
      this.lastSampleAt = now;
      libkg.scorerInit(this.scorer, this.movement.state);
      this.live.fill(0);
      this.live[Live.advice] = Advice.noData;
    }
  }

  /** The knees that count, for the labels of the figure. */
  knees(sample: Float64Array): [number, number] {
    return [0, 1].map((side) => (
      this.movement.measures(side) ? sample[Sample.leftKnee + side] : Number.NaN
    )) as [number, number];
  }

  addSample(sample: Float64Array, now: number): void {
    const knees = this.knees(sample);
    this.lastSampleAt = now;
    this.measured = knees.some(Number.isFinite);
    this.update(now);
    const before = this.recent[this.recent.length - 1];
    // The clock of the phone can be set back.
    if (this.state !== 'running' || (before !== undefined && !(sample[Sample.tMs] > before[Sample.tMs]))) {
      return;
    }
    const step = before === undefined ? 0 : (sample[Sample.tMs] - before[Sample.tMs]) / 1000;
    this.recent.push(sample);
    while (sample[Sample.tMs] - this.recent[0][Sample.tMs] > RECENT_MS) {
      this.recent.shift();
    }
    const { live } = this;
    const events = libkg.scorerPush(this.scorer, sample, live);
    if ((events & ScoreEvent.started) !== 0) {
      this.startTrace(sample[Sample.tMs]);
    } else if (live[Live.phase] === Phase.moving || (events & ScoreEvent.finished) !== 0) {
      const { x, y } = this.trace;
      x.push(x.length === 0 ? 0 : x[x.length - 1] + step);
      knees.forEach((knee, side) => y[side].push(knee - live[Live.leftZero + side]));
    }
    if ((events & ScoreEvent.finished) !== 0) {
      this.showRepetition();
    } else if ((events & ScoreEvent.dropped) !== 0) {
      this.advice = `This one did not count. ${this.liveAdvice()}`;
    }
    if ((events & ScoreEvent.done) !== 0) {
      this.finish();
    }
  }

  view(sources: Sources, now: number): TryView {
    const anything = sources.device || sources.camera;
    const { movement, live } = this;
    const view: TryView = {
      state: this.state,
      status: '',
      countdown: 0,
      score: this.score,
      caption: this.caption,
      advice: this.advice,
      match: this.match === null ? '' : matchText(this.match, movement),
      matchBad: this.match !== null && this.match !== Match.same,
      progress: 0,
      parts: [],
    };
    if (this.state === 'ready') {
      view.status = anything ? 'Watch the figure, then press Start' : 'Connect the device or start the camera first.';
      view.advice = movement.description;
      if (anything && !movement.checkedByCamera) {
        view.match = matchText(Match.notChecked, movement);
      } else if (anything && !sources.camera) {
        view.match = 'The camera is off: it cannot check that you do the same movement, and you get at most '
          + `${scoreText(MOVEMENT_UNCHECKED_LIMIT)} of 10.`;
      }
      view.matchBad = view.match !== '';
    } else if (this.state === 'countdown') {
      view.countdown = Math.max(1, Math.ceil((this.startsAt - now) / 1000));
      view.status = `Go to the start pose: ${view.countdown}`;
      view.advice = 'Stand still until the countdown is over.';
    } else if (this.state === 'running') {
      if (!this.measured || now - this.lastSampleAt > NO_DATA_MS) {
        view.status = 'Nothing is measured';
        view.advice = adviceText(Advice.noData, 0);
      } else {
        view.status = this.liveStatus();
        if (live[Live.phase] === Phase.moving) {
          view.progress = Math.min(Math.max(live[Live.progress], 0), 1);
          if (movement.kind === MovementKind.hold) {
            view.advice = live[Live.advice] === Advice.good ? 'Good, stay like this.' : this.liveAdvice();
          }
        }
      }
    } else {
      this.showTotal(view);
    }
    return view;
  }

  private clear(): void {
    this.trace = emptyTrace();
    this.score = '';
    this.caption = '';
    this.advice = '';
    this.match = null;
  }

  private liveAdvice(): string {
    return adviceText(this.live[Live.advice], this.live[Live.adviceValue]);
  }

  private liveStatus(): string {
    const { live, movement } = this;
    const hold = movement.kind === MovementKind.hold;
    const target = movement.repetitions;
    const next = Math.min(live[Live.repetitions] + 1, target);
    if (live[Live.phase] === Phase.waiting) {
      return live[Live.advice] === Advice.noData ? 'Stand still in the start pose' : this.liveAdvice();
    }
    if (live[Live.phase] === Phase.ready) {
      return hold ? `Go into the pose of the figure (${next} of ${target})` : `Now repetition ${next} of ${target}`;
    }
    return hold ? `Hold: ${Math.trunc(live[Live.holdS])} of ${Math.round(movement.info[Info.holdS])} s`
      : `Repetition ${next} of ${target}`;
  }

  /** libkg notices a repetition a little late: its beginning is drawn afterwards. */
  private startTrace(now: number): void {
    const elapsed = Number.isFinite(this.live[Live.elapsedS]) ? this.live[Live.elapsedS] : 0;
    this.trace = emptyTrace();
    this.recent.forEach((sample) => {
      const x = elapsed - (now - sample[Sample.tMs]) / 1000;
      if (x >= 0) {
        this.trace.x.push(x);
        this.knees(sample).forEach((knee, side) => this.trace.y[side].push(knee - this.live[Live.leftZero + side]));
      }
    });
  }

  private finish(): void {
    if ((libkg.scorerFinish(this.scorer, this.live) & ScoreEvent.finished) !== 0) {
      this.showRepetition(); // a pose that was still held
    }
    this.state = 'finished';
  }

  private showRepetition(): void {
    const { result } = this;
    libkg.scorerResult(this.scorer, 0, result);
    this.score = scoreText(result[Score.score]);
    this.caption = `of 10 for repetition ${this.live[Live.repetitions]}`;
    this.advice = adviceText(result[Score.advice], result[Score.adviceValue]);
    this.match = result[Score.match];
  }

  private showTotal(view: TryView): void {
    const { result, movement } = this;
    libkg.scorerResult(this.scorer, 1, result);
    const [done, target] = [result[Score.repetitions], result[Score.target]];
    view.progress = 1;
    if (done === 0) {
      view.status = 'No repetition was finished';
      view.advice = 'There is no score. Watch the figure and try again.';
      view.score = '';
      view.caption = '';
      view.match = '';
      return;
    }
    view.status = 'Your result';
    view.score = scoreText(result[Score.score]);
    view.caption = done < target ? `of 10, for ${done} of ${target} repetitions` : `of 10, for all ${target} repetitions`;
    view.advice = adviceText(result[Score.advice], result[Score.adviceValue]);
    view.match = matchText(result[Score.match], movement);
    view.matchBad = result[Score.match] !== Match.same;
    view.parts = partNames(movement.kind).slice(0, PART_COUNT).map((name, p) => {
      const possible = result[Score.possible + p];
      return {
        name,
        points: possible > 0 ? `${scoreText(result[Score.points + p])} of ${scoreText(possible)}` : 'not judged',
      };
    });
  }
}

export interface Band {
  x: number[];
  wanted: number[];
  low: number[];
  high: number[];
}

/** The curve to copy with what is allowed around it, over the time of one repetition. */
export function allowedBand(movement: Movement): Band {
  const factor = movement.info[Info.kneeSource] === KneeSource.camera ? 1.5 : 1;
  const sides = [SideIndex.left, SideIndex.right].filter((side) => movement.measures(side));
  const band: Band = { x: [], wanted: [], low: [], high: [] };
  for (let i = 0; i < MOVEMENT_POINTS; i += 1) {
    const knees = sides.map((side) => movement.curve[4 * i + side]);
    const room = sides.map((side) => factor * movement.curve[4 * i + 2 + side]);
    band.x.push((movement.durationS * i) / (MOVEMENT_POINTS - 1));
    band.wanted.push(knees.reduce((a, b) => a + b, 0) / knees.length);
    band.low.push(Math.min(...knees.map((knee, s) => knee - room[s])));
    band.high.push(Math.max(...knees.map((knee, s) => knee + room[s])));
  }
  return band;
}
