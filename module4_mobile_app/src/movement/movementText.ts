/**
 * @file movementText.ts
 * @brief The sentences of the movement pages, the same as in the desktop program
 *        (module2_desktop/src/movement/movement_text.cpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import {
  Advice, BuildResult, Built, Info, KneeSource, Match, MOVEMENT_UNCHECKED_LIMIT, MovementKind,
} from '../../modules/knee-goniometer';
import type { Movement } from './movement';

const degrees = (value: number) => `${Math.round(value)}°`;
const seconds = (value: number) => `${value.toFixed(1)} s`;

/** Points of 100 as a score out of 10. */
export const scoreText = (score: number) => (Math.min(Math.max(score, 0), 100) / 10).toFixed(1);

export function adviceText(kind: number, value: number): string {
  const angle = degrees(value);
  const time = seconds(Math.max(0.1, value)); // never "0.0 s"
  switch (kind) {
    case Advice.good: return 'Good. Keep doing it like this.';
    case Advice.bendDeeper: return `Bend your knees about ${angle} more.`;
    case Advice.bendLess: return `Bend your knees about ${angle} less.`;
    case Advice.straighten: return `Straighten your knees completely, ${angle} are missing.`;
    case Advice.slower: return `Slower: take about ${time} longer.`;
    case Advice.faster: return `A little faster: about ${time} less.`;
    case Advice.leftMore: return `Bend your left knee about ${angle} more, like the right one.`;
    case Advice.rightMore: return `Bend your right knee about ${angle} more, like the left one.`;
    case Advice.followFigure: return 'Move evenly, in the same way as the figure.';
    case Advice.keepStill: return 'Keep still, your knees moved.';
    case Advice.holdLonger: return `Hold the pose longer, ${time} were missing.`;
    case Advice.otherMovement:
      return 'This looks like another movement. Watch the hips and the upper body of the figure.';
    case Advice.trunkUpright: return `Keep your upper body more upright, by about ${angle}.`;
    case Advice.trunkForward: return `Lean your upper body forward by about ${angle}.`;
    case Advice.hipDeeper: return 'Sit back more, so that your hips go lower.';
    case Advice.goToStart: return 'Go to the start pose of the figure.';
    case Advice.standStill: return 'Keep still for a moment.';
    case Advice.noData: return 'Your knees are not measured. Check the device, or step into the picture.';
    default: return '';
  }
}

export function matchText(match: number, movement: Movement): string {
  if (match === Match.same) {
    return 'Same movement, checked with the camera';
  }
  if (match === Match.other) {
    return 'Not the same movement';
  }
  return `Movement not checked, ${movement.checkedByCamera
    ? 'the camera was off or did not see you' : 'it was recorded without a camera'}: `
    + `at most ${scoreText(MOVEMENT_UNCHECKED_LIMIT)} of 10`;
}

/** What the four parts of the score are called. */
export const partNames = (kind: number) => (kind === MovementKind.hold
  ? ['Keeping still', 'Knee angle', 'Time in the pose', 'Left and right alike']
  : ['Course of the movement', 'Depth', 'Tempo', 'Left and right alike']);

export function kindName(kind: number): string {
  switch (kind) {
    case MovementKind.cyclic: return 'Down and up again';
    case MovementKind.hold: return 'Hold a pose';
    case MovementKind.single: return 'Once from start to end';
    default: return 'Find out by itself';
  }
}

/** One line for the list. */
export function summaryText({ kind, durationS, info, repetitions }: Movement): string {
  return kind === MovementKind.hold
    ? `${kindName(kind)} for ${seconds(info[Info.holdS])}` : `${kindName(kind)}, ${repetitions} × ${seconds(durationS)}`;
}

/** Everything worth knowing about a movement, one fact per line. */
export function facts(movement: Movement): string[] {
  const { info, kind, repetitions } = movement;
  const hold = kind === MovementKind.hold;
  const legs = [0, 1].filter((side) => movement.measures(side));
  const each = (value: (side: number) => number) => (
    legs.map((side) => `${side === 0 ? 'left' : 'right'} ${degrees(value(side))}`).join(', ')
  );
  const high = (side: number) => info[Info.leftHigh + 2 * side];
  const recorded = info[Info.recorded];
  const source = info[Info.kneeSource] === KneeSource.camera ? 'knees from the camera' : 'knees from the device';
  return [
    hold ? `${kindName(kind)} for ${seconds(info[Info.holdS])}` : `${kindName(kind)}, ${seconds(movement.durationS)} each time`,
    repetitions === 1 ? 'Do it once' : `Do it ${repetitions} times`,
    `Knee bent up to: ${each(high)}`,
    ...(hold ? [] : [`Range: ${each((side) => high(side) - info[Info.leftLow + 2 * side])}`]),
    recorded === 0 ? 'Calculated, not recorded from a person'
      : `${recorded === 1 ? 'Recorded once' : `Average of ${recorded} recorded repetitions`}, ${source}`,
    movement.checkedByCamera ? 'The camera checks that it is the same movement'
      : `Without camera check: at most ${scoreText(MOVEMENT_UNCHECKED_LIMIT)} of 10`,
  ];
}

/** Why a recording gave no movement. */
export function buildProblem(result: number, report: Float64Array): string {
  switch (result) {
    case BuildResult.ok: return '';
    case BuildResult.noAngles:
      return 'The knees were not measured most of the time. Check the device or the camera and record again.';
    case BuildResult.kneeMissing:
      return report[Built.missing] === 0
        ? 'The left knee was not measured. Record again, or choose the right leg.'
        : 'The right knee was not measured. Record again, or choose the left leg.';
    case BuildResult.tooShort: return 'This was too short. Do the movement slower and record again.';
    case BuildResult.tooLong: return 'This was too long: one repetition may take 20 s, everything 3 minutes.';
    case BuildResult.nothingMoved: return 'The knees hardly moved. At least 15° are needed.';
    case BuildResult.notClosed:
      return 'The movement did not come to its end. Go back to the start pose before you press Stop.';
    case BuildResult.notHeld: return 'No pose was held. Keep still for some seconds, or choose another kind.';
    case BuildResult.gaps:
      return 'There are holes in the measurement. Check the device or the camera and record again.';
    default: return 'Check the name and the description, then record again.';
  }
}
