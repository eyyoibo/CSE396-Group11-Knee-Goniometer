/**
 * @file movement.ts
 * @brief A movement of the library: an object of libkg (kg/movement.h) and its values.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import {
  ANGLE_HIP, ANGLE_KNEE, ANGLES, Build, Built, Info, Kind, libkg, MOVEMENT_DESCRIPTION_BYTES, MOVEMENT_FILE_CAPACITY,
  MOVEMENT_POINTS, MovementKind, MovementText, newState, Sample, State, Status,
} from '../../modules/knee-goniometer';

const encode = (text: string) => new TextEncoder().encode(text);

function textOf(state: State, which: number): string {
  const out = new Uint8Array(MOVEMENT_DESCRIPTION_BYTES);
  return new TextDecoder().decode(out.subarray(0, libkg.movementText(state, which, out, out.length)));
}

/** Not changed after it was made: another text or version gives a new object. */
export class Movement {
  readonly id: string;
  readonly name: string;
  readonly description: string;
  /** Values of Info. */
  readonly info = new Float64Array(Info.values);
  /** MOVEMENT_POINTS times left knee, right knee, left tolerance, right tolerance. */
  readonly curve = new Float64Array(4 * MOVEMENT_POINTS);
  /** The person sits during the whole movement: something to sit on is drawn. */
  readonly sitting: boolean;
  /** Leg nearer to the viewer: 0 left, 1 right. */
  readonly nearSide: 0 | 1;

  constructor(readonly state: State) {
    this.id = textOf(state, MovementText.id);
    this.name = textOf(state, MovementText.name);
    this.description = textOf(state, MovementText.description);
    libkg.movementInfo(state, this.info);
    libkg.movementCurve(state, this.curve);

    const { info } = this;
    const pose = new Float64Array(ANGLES);
    let sitting = this.kind !== MovementKind.hold;
    for (let i = 0; i < MOVEMENT_POINTS; i += 1) {
      this.poseAt(i / (MOVEMENT_POINTS - 1), pose);
      sitting = sitting && Math.min(pose[ANGLE_HIP], pose[ANGLE_HIP + 1]) > 60;
    }
    this.sitting = sitting;
    if (this.measures(0) !== this.measures(1)) {
      this.nearSide = this.measures(0) ? 0 : 1;
    } else {
      this.nearSide = info[Info.leftSeen] !== 0 && info[Info.rightSeen] === 0 ? 0 : 1;
    }
  }

  get kind(): number {
    return this.info[Info.kind];
  }

  get durationS(): number {
    return this.info[Info.durationS];
  }

  get repetitions(): number {
    return this.info[Info.target];
  }

  get checkedByCamera(): boolean {
    return this.info[Info.fromCamera] !== 0;
  }

  /** Whether the knee of a side (0 left, 1 right) counts. */
  measures(side: number): boolean {
    return this.info[Info.leftMeasured + side] !== 0;
  }

  /** Joint angles at 0 (start) to 1 (end). */
  poseAt(fraction: number, out: Float64Array): void {
    libkg.movementPose(this.state, fraction, out);
  }

  /** Knee angles for a label, NaN if the knee does not count. */
  kneeLabels(angles: Float64Array): [number, number] {
    return [0, 1].map((s) => (this.measures(s) ? angles[ANGLE_KNEE + s] : Number.NaN)) as [number, number];
  }

  /** Contents of a .kgmove file; null if a value is outside its limits. */
  toFile(): Uint8Array | null {
    const file = new Uint8Array(MOVEMENT_FILE_CAPACITY + 1);
    const length = libkg.movementWrite(this.state, file, file.length);
    return length > 0 ? file.slice(0, length) : null;
  }

  withVersion(version: number): Movement {
    const state = this.state.slice();
    libkg.movementSetVersion(state, version);
    return new Movement(state);
  }

  /** Result is Status.size for an empty or too long text, another error for characters that cannot be saved. */
  withText(name: string, description: string): { movement: Movement | null; status: number } {
    const state = this.state.slice();
    const status = setText(state, name, description);
    return { movement: status === Status.ok ? new Movement(state) : null, status };
  }
}

/** A NUL would end the text early: libkg refuses it as a character that cannot be saved. */
function setText(state: State, name: string, description: string): number {
  if (`${name}${description}`.includes('\0')) {
    return Status.format;
  }
  const texts = encode(`${name}\0${description}\0`);
  return libkg.movementSetText(state, texts, texts.length);
}

/** Whether libkg would take these texts, before there is a movement. */
export const checkText = (name: string, description: string): number => (
  setText(exampleMovement().state.slice(), name, description)
);

export function exampleMovement(): Movement {
  const state = newState(Kind.movement);
  libkg.movementExample(state);
  return new Movement(state);
}

/** null if the file is damaged, too long or none of ours. */
export function movementFromFile(file: Uint8Array): Movement | null {
  const state = newState(Kind.movement);
  return file.length <= MOVEMENT_FILE_CAPACITY && libkg.movementRead(state, file, file.length) === Status.ok
    ? new Movement(state) : null;
}

export interface MovementOptions {
  id: string;
  name: string;
  description: string;
  /** MovementKind and MovementLegs; auto = found by libkg. */
  kind: number;
  legs: number;
  /** 0 = as recorded. */
  repetitions: number;
  holdS: number;
}

/** Makes a movement from a recording (rows of Sample). */
export function buildMovement(samples: Float64Array, options: MovementOptions) {
  const count = samples.length / Sample.values;
  const state = newState(Kind.movement);
  const values = new Float64Array(Build.options);
  values[Build.createdS] = Math.floor(Date.now() / 1000);
  values[Build.kind] = options.kind;
  values[Build.legs] = options.legs;
  values[Build.target] = options.repetitions;
  values[Build.holdS] = options.holdS;
  const texts = encode(`${options.id}\0${options.name}\0${options.description}\0`);
  const report = new Float64Array(Built.values);
  const result = libkg.movementBuild(
    state, new Uint8Array(libkg.movementWorkSize(count)), samples, count, values, texts, texts.length, report,
  );
  return { result, report, movement: result === 0 ? new Movement(state) : null };
}
