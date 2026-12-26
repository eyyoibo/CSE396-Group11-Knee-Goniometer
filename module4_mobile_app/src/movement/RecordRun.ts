/**
 * @file RecordRun.ts
 * @brief Recording of a new movement: countdown, recording, preview.
 *
 * The states and the texts are those of the desktop program
 * (module2_desktop/src/movement/record_page.cpp). Without a timer, like TryRun.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import {
  BuildResult, Built, MOVEMENT_MAX_RECORD_S, MovementKind, MovementLegs, Sample, Status,
} from '../../modules/knee-goniometer';
import { newId } from '../utils/newId';
import { buildMovement, checkText, Movement } from './movement';
import { isNameFree } from './MovementStore';
import { buildProblem, facts } from './movementText';
import { emptyTrace, KneeTrace, Sources } from './sample';

export type RecordState = 'form' | 'countdown' | 'recording' | 'preview';

export interface RecordForm {
  name: string;
  description: string;
  kind: number;
  legs: number;
  /** 0 = as recorded. */
  repetitions: number;
  holdS: number;
}

export const NEW_FORM: RecordForm = {
  name: '', description: '', kind: MovementKind.auto, legs: MovementLegs.auto, repetitions: 0, holdS: 0,
};

export interface RecordView {
  state: RecordState;
  status: string;
  details: string[];
  countdown: number;
  seconds: number;
}

/** Why the name or the description cannot be used; null = they can. */
export function formProblem({ name, description }: RecordForm, movements: readonly Movement[]): string | null {
  if (name.trim() === '') {
    return 'Give the movement a name.';
  }
  if (!isNameFree(movements, name)) {
    return 'There is already a movement with this name.';
  }
  const status = checkText(name, description);
  if (status === Status.ok) {
    return null;
  }
  return status === Status.size ? 'The name or the description is too long.' : 'The text has characters that cannot be saved.';
}

export class RecordRun {
  state: RecordState = 'form';
  /** The result while state is 'preview'; null = the recording cannot be used. */
  movement: Movement | null = null;
  trace: KneeTrace = emptyTrace();
  private samples: Float64Array[] = [];
  private startsAt = 0;
  private problem: string[] = [];
  private readonly id = newId();

  start(now: number, countdownS: number): void {
    this.reset();
    this.state = 'countdown';
    this.startsAt = now + countdownS * 1000;
    this.update(now);
  }

  update(now: number): void {
    if (this.state === 'countdown' && now >= this.startsAt) {
      this.state = 'recording';
    }
  }

  /** Back to the form; the recording is forgotten. */
  reset(): void {
    this.state = 'form';
    this.movement = null;
    this.samples = [];
    this.trace = emptyTrace();
    this.problem = [];
  }

  stop(form: RecordForm): void {
    if (this.state === 'recording') {
      this.state = 'preview';
      this.build(form);
    } else {
      this.reset();
    }
  }

  addSample(sample: Float64Array, now: number, form: RecordForm): void {
    this.update(now);
    const t = sample[Sample.tMs];
    const last = this.samples[this.samples.length - 1];
    if (this.state !== 'recording' || (last !== undefined && t <= last[Sample.tMs])) {
      return;
    }
    this.samples.push(sample);
    const seconds = (t - this.samples[0][Sample.tMs]) / 1000;
    this.trace.x.push(seconds);
    this.trace.y[0].push(sample[Sample.leftKnee]);
    this.trace.y[1].push(sample[Sample.rightKnee]);
    if (seconds >= MOVEMENT_MAX_RECORD_S - 1) {
      this.stop(form);
    }
  }

  /** Another choice in the form: the same recording, seen in another way. */
  build(form: RecordForm): void {
    if (this.state !== 'preview') {
      return;
    }
    const all = new Float64Array(this.samples.length * Sample.values);
    this.samples.forEach((sample, i) => all.set(sample, i * Sample.values));
    // The texts are checked again when they are saved.
    const { result, report, movement } = buildMovement(all, {
      ...form, id: this.id, name: form.name.trim() === '' ? '-' : form.name,
    });
    this.movement = movement;
    this.problem = [];
    if (result !== BuildResult.ok) {
      this.problem.push(buildProblem(result, report));
      return;
    }
    if (report[Built.leftOut] > 0) {
      this.problem.push(`${report[Built.leftOut]} of ${report[Built.found]} repetitions were left out, `
        + 'they were not like the others');
    }
    if (report[Built.zeroDoubtful] !== 0) {
      this.problem.push('The straight knee did not read 0°. Set the zero of the device while you stand straight, '
        + 'and record again.');
    }
  }

  view({ device, camera }: Sources, now: number): RecordView {
    const live = device || camera;
    const { x } = this.trace;
    const view: RecordView = {
      state: this.state, status: '', details: [], countdown: 0, seconds: x.length === 0 ? 0 : x[x.length - 1],
    };
    if (this.state === 'form') {
      view.status = live ? 'Ready to record' : 'Connect the device or start the camera first.';
      view.details = !live ? ['A movement is made only from what was really measured.'] : [
        'Stand still in the start pose, do the movement about five times, and stand still again before you press Stop.',
        ...(camera ? [] : ['The camera is off: the program could not check later that somebody does the same movement.']),
      ];
    } else if (this.state === 'countdown') {
      view.countdown = Math.max(1, Math.ceil((this.startsAt - now) / 1000));
      view.status = `Go to the start pose: ${view.countdown}`;
      view.details = ['The recording starts after the countdown.'];
    } else if (this.state === 'recording') {
      view.status = 'Recording';
      view.details = [live ? 'Do the movement at a calm, even tempo. Then stand still and press Stop.'
        : 'Nothing is measured now. Check the device and the camera.'];
    } else {
      view.status = this.movement === null ? 'This recording cannot be used' : 'This is what was recorded';
      view.details = [...(this.movement === null ? [] : facts(this.movement)), ...this.problem];
    }
    return view;
  }
}
