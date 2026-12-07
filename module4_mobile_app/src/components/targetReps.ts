/**
 * @file targetReps.ts
 * @brief Counts how many times each knee reaches a chosen target angle.
 *
 * A reach counts once. The knee must drop at least 10° below the target
 * before the next reach counts. The saved measurement is not changed.
 */

import { Vibration } from 'react-native';

import { displayedFlexion } from './legGeometry';

export const TARGET_MIN = 10;
export const TARGET_MAX = 150;
export const TARGET_STEP = 10;
export const DEFAULT_TARGET = 40;
/** Degrees the knee must fall before another reach can count. */
export const REARM_MARGIN = 10;

export type KneeSide = 'left' | 'right';

export interface RepState {
  leftArmed: boolean;
  rightArmed: boolean;
  leftCount: number;
  rightCount: number;
}

export const freshReps = (): RepState => ({
  leftArmed: true,
  rightArmed: true,
  leftCount: 0,
  rightCount: 0,
});

interface LegStep {
  armed: boolean;
  count: number;
  reached: boolean;
}

function stepLeg(angle: number, armed: boolean, count: number, target: number): LegStep {
  const shown = displayedFlexion(angle);
  if (!Number.isFinite(shown)) {
    return { armed, count, reached: false };
  }
  if (armed && shown >= target) {
    return { armed: false, count: count + 1, reached: true };
  }
  if (!armed && shown <= target - REARM_MARGIN) {
    return { armed: true, count, reached: false };
  }
  return { armed, count, reached: false };
}

export interface TargetPair {
  left: number;
  right: number;
}

const clampTarget = (next: number) => Math.min(TARGET_MAX, Math.max(TARGET_MIN, next));

let targets: TargetPair = { left: DEFAULT_TARGET, right: DEFAULT_TARGET };
let reps = freshReps();
let lastPacket = -1;

export function getTargets(): TargetPair {
  return targets;
}

export function getReps(): RepState {
  return reps;
}

export function resetTargetSession(): void {
  targets = { left: DEFAULT_TARGET, right: DEFAULT_TARGET };
  reps = freshReps();
  lastPacket = -1;
}

/** Changes one knee's target and clears only that knee's count. */
export function changeTarget(side: KneeSide, next: number): { targets: TargetPair; reps: RepState } {
  targets = { ...targets, [side]: clampTarget(next) };
  reps = side === 'left'
    ? { ...reps, leftArmed: true, leftCount: 0 }
    : { ...reps, rightArmed: true, rightCount: 0 };
  lastPacket = -1;
  return { targets, reps };
}

export function resetReps(): RepState {
  reps = freshReps();
  lastPacket = -1;
  return reps;
}

export function clearRepsForNewConnection(): RepState {
  reps = freshReps();
  lastPacket = -1;
  return reps;
}

/**
 * Updates the counts from one screen refresh. The same packet id is ignored,
 * so a repeated render does not count twice.
 */
export interface Reach {
  side: KneeSide;
  target: number;
}

/** What the dashboard shows after measurement stops. The CSV is not involved. */
export interface StopSummary {
  leftMax: number;
  rightMax: number;
  leftCount: number;
  rightCount: number;
  leftTarget: number;
  rightTarget: number;
}

export function buildStopSummary(
  leftMax: number,
  rightMax: number,
  reps: RepState,
  targets: TargetPair,
): StopSummary {
  return {
    leftMax: displayedFlexion(leftMax),
    rightMax: displayedFlexion(rightMax),
    leftCount: reps.leftCount,
    rightCount: reps.rightCount,
    leftTarget: targets.left,
    rightTarget: targets.right,
  };
}

export function observeAngles(
  left: number,
  right: number,
  streaming: boolean,
  packetId: number,
): { reps: RepState; reached: Reach[]; targets: TargetPair } {
  if (!streaming || packetId === lastPacket) {
    return { reps, reached: [], targets };
  }
  lastPacket = packetId;
  const leftStep = stepLeg(left, reps.leftArmed, reps.leftCount, targets.left);
  const rightStep = stepLeg(right, reps.rightArmed, reps.rightCount, targets.right);
  reps = {
    leftArmed: leftStep.armed,
    rightArmed: rightStep.armed,
    leftCount: leftStep.count,
    rightCount: rightStep.count,
  };
  const reached: Reach[] = [];
  if (leftStep.reached) {
    reached.push({ side: 'left', target: targets.left });
  }
  if (rightStep.reached) {
    reached.push({ side: 'right', target: targets.right });
  }
  return { reps, reached, targets };
}

/** Short buzz. On the phone this vibrates; the browser buzzes when it can. */
export function buzz(): void {
  try {
    Vibration.vibrate(60);
  } catch {
    // The web build has no vibrator.
  }
  const nav = globalThis.navigator as (Navigator & { vibrate?: (ms: number) => boolean }) | undefined;
  nav?.vibrate?.(60);
}
