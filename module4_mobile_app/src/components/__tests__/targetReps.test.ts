import {
  changeTarget,
  observeAngles,
  resetTargetSession,
} from '../targetReps';

beforeEach(() => {
  resetTargetSession();
});

describe('observeAngles', () => {
  it('counts a knee once when it reaches the target, then again after it drops', () => {
    changeTarget('left', 40);
    changeTarget('right', 40);
    expect(observeAngles(10, 0, true, 1).reached).toEqual([]);

    const hit = observeAngles(40, 5, true, 2);
    expect(hit.reached).toEqual([{ side: 'left', target: 40 }]);
    expect(hit.reps.leftCount).toBe(1);
    expect(hit.reps.rightCount).toBe(0);

    const held = observeAngles(70, 5, true, 3);
    expect(held.reached).toEqual([]);
    expect(held.reps.leftCount).toBe(1);

    observeAngles(29, 5, true, 4);
    const again = observeAngles(41, 40, true, 5);
    expect(again.reached).toEqual([
      { side: 'left', target: 40 },
      { side: 'right', target: 40 },
    ]);
    expect(again.reps.leftCount).toBe(2);
    expect(again.reps.rightCount).toBe(1);
  });

  it('treats a negative reading as straight, so it does not count', () => {
    changeTarget('left', 40);
    changeTarget('right', 40);
    const result = observeAngles(-5, -8, true, 1);
    expect(result.reached).toEqual([]);
    expect(result.reps.leftCount).toBe(0);
  });

  it('does not count while measurement is paused, and ignores a repeated packet', () => {
    changeTarget('left', 40);
    changeTarget('right', 40);
    expect(observeAngles(90, 90, false, 1).reps.leftCount).toBe(0);
    observeAngles(90, 0, true, 2);
    expect(observeAngles(90, 0, true, 2).reps.leftCount).toBe(1);
  });

  it('keeps each target inside 10 to 150 and clears only that knee', () => {
    observeAngles(80, 90, true, 1);
    const next = changeTarget('right', 200);
    expect(next.targets.right).toBe(150);
    expect(next.targets.left).toBe(40);
    expect(next.reps.rightCount).toBe(0);
    expect(next.reps.leftCount).toBe(1);
    expect(changeTarget('left', 0).targets.left).toBe(10);
  });

  it('uses a separate target for each knee', () => {
    changeTarget('left', 30);
    changeTarget('right', 80);
    const result = observeAngles(35, 50, true, 1);
    expect(result.reached).toEqual([{ side: 'left', target: 30 }]);
    expect(result.reps.rightCount).toBe(0);
  });
});
