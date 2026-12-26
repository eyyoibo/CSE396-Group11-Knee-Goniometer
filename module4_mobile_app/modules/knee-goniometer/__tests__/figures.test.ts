/**
 * @file figures.test.ts
 * @brief The figures, movements and the session summary through the arrays of the app.
 *
 * The calculations have their own tests in tests/; these check that every value
 * arrives at its place.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import {
  Advice, ANGLE_KNEE, ANGLES, Body, BodyState, Build, BuildResult, Built, CameraEvent, Draw, Info, Kind, KneeSource, Layout,
  libkg, Live, Match, MOVEMENT_FILE_CAPACITY, MOVEMENT_POINTS, MovementKind, MovementLegs, MovementText, newState,
  PERSON_VALUES, Phase, Pose, ROW_VALUES, Sample, Score, ScoreEvent, State, Status, Summary, SUMMARY_WORK, View,
} from '../index';

const START_MS = 1.8e12;
const encode = (...texts: string[]) => new TextEncoder().encode(texts.map((text) => `${text}\0`).join(''));

/** One frame of a synthetic person in front of the camera. */
function frame(left: number, right: number, camera: number = CameraEvent.person): Float64Array {
  const input = new Float64Array(Body.values);
  const person = new Float64Array(PERSON_VALUES);
  libkg.person(left, right, 1, 0, 4 / 3, person);
  input[Body.camera] = camera;
  input[Body.aspect] = 4 / 3;
  input[Body.leftKnee] = Number.NaN;
  input[Body.rightKnee] = Number.NaN;
  input[Body.hasWorld] = 1;
  input.set(person, Body.image);
  return input;
}

describe('body', () => {
  it('rests without a person and follows one that comes', () => {
    const body = newState(Kind.body);
    const pose = new Float64Array(Pose.values);
    libkg.bodyInit(body);
    libkg.bodyUpdate(body, START_MS, frame(0, 0, CameraEvent.noPerson), pose);
    expect(pose[Pose.state]).toBe(BodyState.rest);
    for (let i = 1; i <= 90; i += 1) {
      libkg.bodyUpdate(body, START_MS + i * 33, frame(70, 70), pose);
    }
    expect(pose[Pose.state]).toBe(BodyState.tracking);
    expect(pose[Pose.angles + ANGLE_KNEE + 1]).toBeCloseTo(70, 0);
    expect(pose[Pose.rightCameraKnee]).toBeCloseTo(70, 0);
    expect(pose[Pose.rightSeen]).toBe(1);
    expect(pose[Pose.nearSide]).toBe(1);
    libkg.bodyReset(body);
    libkg.bodyUpdate(body, START_MS + 4000, frame(0, 0, CameraEvent.off), pose);
    expect(pose[Pose.state]).toBe(BodyState.rest);
    expect(pose[Pose.angles + ANGLE_KNEE]).toBeCloseTo(0, 0);
  });

  it('sits down and draws the 2D figure at the encoder angles', () => {
    const body = newState(Kind.body);
    const view = new Float64Array(View.values);
    const drawing = new Float64Array(Layout.values);
    const input = frame(0, 0, CameraEvent.off);
    input[Body.leftKnee] = 40;
    input[Body.rightKnee] = 55;
    input[Body.fromEncoders] = 1;
    libkg.bodyInit(body);
    libkg.bodySitting(body, 1);
    for (let i = 0; i < 120; i += 1) {
      libkg.figureUpdate(body, START_MS + i * 33, input);
    }
    view.set([360, 400, 30, 60, 26, 40, 50, 40, 55, Number.NaN, 30]);
    libkg.figureLayout(body, view, drawing);
    const leg = (side: number) => drawing.subarray(Layout.legs + side * Draw.values);
    expect(drawing[Layout.seat]).toBeCloseTo(1);
    expect(leg(0)[Draw.angle]).toBe(40);
    expect(Math.abs(leg(1)[Draw.arcSweep])).toBeCloseTo(55);
    expect([leg(0)[Draw.camera], leg(1)[Draw.camera]]).toEqual([0, 1]);
    expect(leg(1)[Draw.ticks]).toBe(6);
    const at = (place: number): [number, number] => [leg(1)[place], leg(1)[place + 1]];
    const angle = libkg.flexionDragged(...at(Draw.hip), ...at(Draw.knee), ...at(Draw.ankle), leg(1)[Draw.sign]);
    expect(angle).toBeCloseTo(55, 0);
    expect(drawing[Layout.points + 2]).toBe(1);
  });
});

const text = (movement: State, which: number) => {
  const out = new Uint8Array(2000);
  return new TextDecoder().decode(out.subarray(0, libkg.movementText(movement, which, out, out.length)));
};

/** Squats of a person: 1 s standing, then one squat every 3 s. */
function squats(count: number, depth: number, hz = 30): Float64Array {
  const total = Math.round((count * 3 + 2) * hz);
  const samples = new Float64Array(total * Sample.values);
  for (let i = 0; i < total; i += 1) {
    const t = i / hz - 1;
    const phase = t > 0 && t < count * 3 ? (1 - Math.cos((2 * Math.PI * t) / 3)) / 2 : 0;
    const sample = samples.subarray(i * Sample.values, (i + 1) * Sample.values);
    sample[Sample.tMs] = START_MS + (i * 1000) / hz;
    sample[Sample.leftKnee] = depth * phase;
    sample[Sample.rightKnee] = depth * phase;
    sample[Sample.leftSource] = KneeSource.encoder;
    sample[Sample.angles + ANGLE_KNEE] = depth * phase;
    sample[Sample.angles + ANGLE_KNEE + 1] = depth * phase;
  }
  return samples;
}

function build(samples: Float64Array, name: string, kind: number = MovementKind.auto) {
  const count = samples.length / Sample.values;
  const movement = newState(Kind.movement);
  const options = new Float64Array(Build.options);
  options.set([1.8e9, kind, MovementLegs.auto, 0, 0]);
  const texts = encode('0f8fad5b-d9cb-469f-a165-70867728950e', name, 'Feet apart.\nSlowly.');
  const report = new Float64Array(Built.values);
  const result = libkg.movementBuild(
    movement, new Uint8Array(libkg.movementWorkSize(count)), samples, count, options, texts, texts.length, report,
  );
  return { movement, result, report };
}

describe('movements', () => {
  it('has an example that goes into a file and back', () => {
    const movement = newState(Kind.movement);
    const copy = newState(Kind.movement);
    const file = new Uint8Array(MOVEMENT_FILE_CAPACITY + 1);
    const info = new Float64Array(Info.values);
    libkg.movementExample(movement);
    const length = libkg.movementWrite(movement, file, file.length);
    expect(length).toBeGreaterThan(1000);
    expect(libkg.movementRead(copy, file, length)).toBe(Status.ok);
    expect(text(copy, MovementText.name)).toBe(text(movement, MovementText.name));
    libkg.movementInfo(copy, info);
    expect(info[Info.kind]).toBe(MovementKind.cyclic);
    expect(info[Info.leftHigh]).toBeGreaterThan(60);
    expect(libkg.movementRead(copy, file, 200)).not.toBe(Status.ok);
  });

  it('makes a movement from a recording and changes its texts', () => {
    const { movement, result, report } = build(squats(4, 80), 'Kniebeuge ğ');
    expect(result).toBe(BuildResult.ok);
    expect(report[Built.found]).toBe(4);
    const info = new Float64Array(Info.values);
    libkg.movementInfo(movement, info);
    expect(info[Info.recorded]).toBe(4);
    expect(info[Info.createdS]).toBe(1.8e9);
    expect(info[Info.leftHigh]).toBeCloseTo(80, 0);
    expect(text(movement, MovementText.name)).toBe('Kniebeuge ğ');
    expect(text(movement, MovementText.description)).toBe('Feet apart.\nSlowly.');
    const pose = new Float64Array(ANGLES);
    libkg.movementPose(movement, 0.5, pose);
    const curve = new Float64Array(4 * MOVEMENT_POINTS);
    libkg.movementCurve(movement, curve);
    expect(curve[50 * 4]).toBeCloseTo(pose[ANGLE_KNEE]);
    expect(curve[50 * 4 + 2]).toBeGreaterThanOrEqual(5);
    libkg.movementSetVersion(movement, 3);
    const texts = encode(' Squat ', '');
    expect(libkg.movementSetText(movement, texts, texts.length)).toBe(Status.ok);
    expect(text(movement, MovementText.name)).toBe('Squat');
    expect(libkg.movementSetText(movement, encode('only one'), 9)).toBe(Status.format);
    libkg.movementInfo(movement, info);
    expect(info[Info.version]).toBe(3);
  });

  it('says why a recording gives no movement', () => {
    expect(build(squats(3, 4), 'x').result).toBe(BuildResult.nothingMoved);
    expect(build(squats(3, 80), 'x', MovementKind.hold).result).not.toBe(BuildResult.ok);
  });

  it('scores a try without a camera with 6 of 10 at most', () => {
    const { movement } = build(squats(3, 80), 'Squat');
    const scorer = newState(Kind.scorer);
    const live = new Float64Array(Live.values);
    const score = new Float64Array(Score.values);
    expect(libkg.scorerInit(scorer, movement)).toBe(Status.ok);
    const samples = squats(3, 80);
    let events = 0;
    for (let i = 0; i < samples.length; i += Sample.values) {
      events |= libkg.scorerPush(scorer, samples.subarray(i, i + Sample.values), live);
    }
    events |= libkg.scorerFinish(scorer, live);
    expect(events).toBe(ScoreEvent.ready | ScoreEvent.started | ScoreEvent.finished | ScoreEvent.done);
    expect(live[Live.phase]).toBe(Phase.done);
    expect(live[Live.repetitions]).toBe(3);
    libkg.scorerResult(scorer, 1, score);
    expect(score[Score.repetitions]).toBe(3);
    expect(score[Score.target]).toBe(3);
    expect(score[Score.match]).toBe(Match.notChecked);
    expect(score[Score.score]).toBeGreaterThan(50);
    expect(score[Score.score]).toBeLessThanOrEqual(60);
    const parts = score.slice(Score.points, Score.points + 4).reduce((a, b) => a + b, 0);
    expect(parts).toBeCloseTo(score[Score.score]);
    libkg.scorerResult(scorer, 0, score);
    expect(score[Score.advice]).toBe(Advice.good);
  });
});

describe('session', () => {
  it('reads a file and summarises it', () => {
    const file = [
      'timestamp_ms,seq,left_count,right_count,left_angle,right_angle,camera_side,camera_angle,camera_ankle,visibility,valid_flag',
      '0,1,0,0,10.0,20.0,left,12.0,1.0,0.9,1',
      '20,2,0,0,30.0,20.0,left,31.0,1.0,0.9,1',
      '60,4,0,0,50.0,20.0,,,,,0',
      '80,5,0',
    ].join('\r\n');
    const bytes = new TextEncoder().encode(file);
    const rows = new Float64Array(10 * ROW_VALUES);
    expect(libkg.csvRead(bytes, bytes.length, rows, 10)).toBe(3);
    const out = new Float64Array(Summary.values);
    libkg.sessionSummary(rows, 3, new Float64Array(3 * SUMMARY_WORK), out);
    expect(out[Summary.rows]).toBe(3);
    expect(out[Summary.durationS]).toBeCloseTo(0.06);
    expect(out[Summary.lost]).toBe(1);
    expect(Array.from(out.subarray(Summary.legs, Summary.legs + 6))).toEqual([3, 10, 50, 30, 40, 2]);
    expect(out[Summary.cameraSide]).toBe(0);
    expect(out[Summary.agreement]).toBe(2);
    expect(out[Summary.agreement + 1]).toBeCloseTo(1.5);
    expect(out[Summary.values - 1]).toBeCloseTo(1);
    expect(libkg.csvRead(bytes.subarray(3), 20, rows, 10)).toBe(Status.format);
  });
});
