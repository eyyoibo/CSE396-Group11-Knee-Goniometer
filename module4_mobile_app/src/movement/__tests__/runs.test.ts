/**
 * @file runs.test.ts
 * @brief A try and a recording from beginning to end, and the figure that shows a movement.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { ANGLE_KNEE, MOVEMENT_POINTS, MovementKind, Sample } from '../../../modules/knee-goniometer';
import { BodyTracker } from '../../figure/BodyTracker';
import { squats } from '../../testing/squats';
import { exampleMovement, Movement } from '../movement';
import { MovementPlayer, personFigure } from '../MovementPlayer';
import { formProblem, NEW_FORM, RecordRun } from '../RecordRun';
import { movementSample } from '../sample';
import { allowedBand, TryRun } from '../TryRun';

const START = 1.8e12;
const DEVICE = { device: true, camera: false };
const BOTH = { device: true, camera: true };
const NOTHING = { device: false, camera: false };

function push(run: TryRun, samples: Float64Array[]): number {
  samples.forEach((sample) => run.addSample(sample, sample[Sample.tMs]));
  return samples[samples.length - 1][Sample.tMs];
}

function recorded(samples: Float64Array[], change = {}): { run: RecordRun; movement: Movement } {
  const run = new RecordRun();
  const form = { ...NEW_FORM, name: 'Squat', ...change };
  run.start(START, 0);
  samples.forEach((sample) => run.addSample(sample, sample[Sample.tMs], form));
  run.stop(form);
  return { run, movement: run.movement as Movement };
}

describe('a try', () => {
  it('counts down, scores every repetition and ends with the total', () => {
    const run = new TryRun(exampleMovement());
    expect(run.view(NOTHING, START).status).toBe('Connect the device or start the camera first.');
    expect(run.view(DEVICE, START)).toMatchObject({ status: 'Watch the figure, then press Start', matchBad: true });
    run.start(START, 3);
    expect(run.view(DEVICE, START)).toMatchObject({ state: 'countdown', countdown: 3, status: 'Go to the start pose: 3' });
    expect(run.view(DEVICE, START + 2500).countdown).toBe(1);

    const samples = squats(5, 90, { startMs: START + 3000 });
    const first = samples.slice(0, 4.5 * 50);
    let now = push(run, first);
    expect(run.view(DEVICE, now)).toMatchObject({ state: 'running', caption: 'of 10 for repetition 1', score: '6.0' });
    now = push(run, samples.slice(first.length));
    const total = run.view(DEVICE, now);
    expect(total).toMatchObject({
      state: 'finished', status: 'Your result', score: '6.0', caption: 'of 10, for all 5 repetitions',
      match: 'Movement not checked, it was recorded without a camera: at most 6.0 of 10', matchBad: true,
    });
    expect(total.parts.map((p) => p.name)).toEqual(['Course of the movement', 'Depth', 'Tempo', 'Left and right alike']);
  });

  it('draws the knees over the curve to copy, without the zero error of the device', () => {
    const run = new TryRun(exampleMovement());
    run.start(START, 0);
    push(run, squats(1, 90, { startMs: START, zero: 8 }));
    const { x, y } = run.trace;
    expect(x.every((t, i) => i === 0 || t > x[i - 1])).toBe(true);
    expect(x[x.length - 1]).toBeGreaterThan(2.5);
    y.forEach((knee) => {
      expect(Math.max(...knee)).toBeGreaterThan(85);
      expect(Math.max(...knee)).toBeLessThan(95);
      expect(Math.min(...knee)).toBeGreaterThan(-5);
      expect(Math.abs(x[knee.indexOf(Math.max(...knee))] - 1.5)).toBeLessThan(0.4);
    });
  });

  it('gives more than 6 when the camera saw the same movement', () => {
    const { movement } = recorded(squats(3, 80, { camera: true }));
    const run = new TryRun(movement);
    expect(run.view(DEVICE, START).match).toContain('The camera is off');
    run.start(START, 0);
    const now = push(run, squats(3, 80, { startMs: START, camera: true }));
    const total = run.view(BOTH, now);
    expect(total).toMatchObject({ match: 'Same movement, checked with the camera', matchBad: false });
    expect(Number(total.score)).toBeGreaterThan(9);
  });

  it('says when nothing is measured, and has no score without a repetition', () => {
    const run = new TryRun(exampleMovement());
    run.start(START, 0);
    const [sample] = squats(1, 0, { startMs: START });
    run.addSample(sample, START);
    expect(run.view(DEVICE, START + 3000)).toMatchObject({ status: 'Nothing is measured' });
    run.stop();
    expect(run.view(DEVICE, START + 3000)).toMatchObject({ state: 'finished', status: 'No repetition was finished', score: '' });
    run.start(START, 5);
    run.stop();
    expect(run.state).toBe('ready');
  });

  it('knows what is allowed around the curve', () => {
    const movement = exampleMovement();
    const band = allowedBand(movement);
    expect(band.x).toHaveLength(MOVEMENT_POINTS);
    expect(band.x[MOVEMENT_POINTS - 1]).toBeCloseTo(movement.durationS);
    expect(Math.max(...band.wanted)).toBeCloseTo(90, 0);
    expect(band.wanted.every((v, i) => band.low[i] < v && v < band.high[i])).toBe(true);
  });
});

describe('a recording', () => {
  it('becomes a movement', () => {
    const { run, movement } = recorded(squats(4, 80));
    expect([movement.name, movement.kind, movement.repetitions]).toEqual(['Squat', MovementKind.cyclic, 4]);
    expect(run.view(DEVICE, START)).toMatchObject({ state: 'preview', status: 'This is what was recorded' });
    run.build({ ...NEW_FORM, name: 'Squat', repetitions: 8 });
    expect(run.movement?.repetitions).toBe(8);
    expect(run.movement?.id).toBe(movement.id);
    run.reset();
    expect([run.state, run.movement, run.trace.x.length]).toEqual(['form', null, 0]);
  });

  it('says why it cannot be used', () => {
    const { run, movement } = recorded(squats(3, 4));
    expect(movement).toBeNull();
    expect(run.view(DEVICE, START)).toMatchObject({
      status: 'This recording cannot be used', details: ['The knees hardly moved. At least 15° are needed.'],
    });
  });

  it('notices a zero that was not set', () => {
    const { run } = recorded(squats(3, 80, { zero: 25 }));
    expect(run.view(DEVICE, START).details.join()).toContain('Set the zero of the device');
  });

  it('stops by itself before libkg refuses the length', () => {
    const run = new RecordRun();
    run.start(START, 0);
    const [sample] = squats(1, 0);
    for (let t = 0; t <= 200; t += 0.5) {
      const next = sample.slice();
      next[Sample.tMs] = START + t * 1000;
      run.addSample(next, START + t * 1000, NEW_FORM);
    }
    expect(run.state).toBe('preview');
    expect(run.view(DEVICE, START).seconds).toBeCloseTo(179);
  });

  it('checks the name before it starts', () => {
    const movements = [exampleMovement()];
    expect(formProblem(NEW_FORM, movements)).toBe('Give the movement a name.');
    expect(formProblem({ ...NEW_FORM, name: 'example:  SQUAT' }, movements)).toBe('There is already a movement with this name.');
    expect(formProblem({ ...NEW_FORM, name: 'x'.repeat(200) }, movements)).toBe('The name or the description is too long.');
    expect(formProblem({ ...NEW_FORM, name: 'Squat' }, movements)).toBeNull();
  });
});

describe('the figure', () => {
  const kneeAfter = (player: MovementPlayer, from: number, seconds: number) => {
    let angle = 0;
    for (let t = 0; t <= seconds * 1000; t += 20) {
      angle = player.step(from + t).angles[ANGLE_KNEE];
    }
    return angle;
  };

  it('does the movement in its tempo, slower or not at all', () => {
    const player = new MovementPlayer(exampleMovement());
    expect(kneeAfter(player, START, 1.5)).toBeCloseTo(90, 0);
    player.paused = true;
    expect(kneeAfter(player, START + 2000, 1)).toBeCloseTo(90, 0);
    const slow = new MovementPlayer(exampleMovement());
    slow.slow = true;
    expect(kneeAfter(slow, START, 1.5)).toBeLessThan(60);
  });

  it('shows the person from the side of the movement, at rest while nothing is measured', () => {
    const movement = exampleMovement();
    const tracker = new BodyTracker();
    const update = tracker.update(START, {
      encoder: { left: Number.NaN, right: Number.NaN }, camera: 'off', latest: null, kneesFromEncoder: false, sitting: false,
      fromFront: true,
    });
    const figure = personFigure(update, movement, [Number.NaN, 12], 'You');
    expect(figure).toMatchObject({ title: 'You', labels: [null, 12], nearSide: movement.nearSide, fromFront: false, cameraLeg: null });
    const rest = personFigure(update, movement, [Number.NaN, Number.NaN], '');
    expect(rest.labels).toEqual([null, null]);
    expect(rest.angles[ANGLE_KNEE]).toBeCloseTo(0);
    expect(movementSample(update)[Sample.fromCamera]).toBe(0);
  });
});
