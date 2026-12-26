/**
 * @file BodyTracker.test.ts
 * @brief What the figures show with and without a board, a camera and a person.
 */

import { BodyState, Draw, Layout, libkg, Pose, SideIndex, View } from '../../../modules/knee-goniometer';
import { liveFigure } from '../../components/figure/Figure3D';
import type { CameraSample } from '../../state/motionPipeline';
import { BodyInput, BodyTracker, NEEDS_BOARD, NOBODY } from '../BodyTracker';
import { simulatedFrame } from '../simulatedCamera';

const NOTHING: BodyInput = {
  encoder: { left: Number.NaN, right: Number.NaN }, camera: 'off', latest: null, kneesFromEncoder: true, sitting: false,
  fromFront: false,
};
const BOARD = { ...NOTHING, encoder: { left: 60, right: 20 } };
const sample = { side: 'left', kneeSmooth: 64, valid: true } as CameraSample;

/** Runs the tracker for some time at 30 Hz; `frame` gives the camera's picture. */
function run(tracker: BodyTracker, from: number, ms: number, input: BodyInput, frame?: (t: number) => ReturnType<typeof simulatedFrame> | null) {
  let update = tracker.update(from, input);
  for (let t = from + 33; t <= from + ms; t += 33) {
    if (frame !== undefined) {
      tracker.addFrame(frame(t), t);
    }
    update = tracker.update(t, input);
  }
  return update;
}

describe('BodyTracker', () => {
  it('rests calmly when nothing is measured', () => {
    const update = run(new BodyTracker(), 0, 2000, NOTHING);
    expect(update.pose[Pose.state]).toBe(BodyState.rest);
    expect(update.labels).toEqual([Number.NaN, Number.NaN]);
    expect(update.note).toBe('');
    expect(update.frame).toBeNull();
  });

  it('bends the knees by the encoders without a camera', () => {
    const update = run(new BodyTracker(), 0, 2000, BOARD);
    expect(update.labels).toEqual([60, 20]);
    const angles = liveFigure(update);
    expect(angles.labels).toEqual([60, 20]);
    expect(angles.cameraLeg).toBeNull();
  });

  it('takes the body from the camera and shows the leg of the camera beside the encoder', () => {
    const tracker = new BodyTracker();
    const update = run(tracker, 0, 2000, { ...BOARD, camera: 'phone', latest: sample }, (t) => simulatedFrame(64, 24, t));
    expect(update.pose[Pose.state]).toBe(BodyState.tracking);
    expect(update.pose[Pose.nearSide]).toBe(SideIndex.left);
    expect(update.labels).toEqual([60, 20]);
    expect(update.cameraKnee).toEqual([64, Number.NaN]);
    expect(update.measuredSide).toBe('left');
    expect(liveFigure(update).cameraLeg).toEqual({ side: 0, knee: 64 });
  });

  it('labels the knees by the camera if the encoders are not wanted or not there', () => {
    [{ ...BOARD, kneesFromEncoder: false }, NOTHING].forEach((input) => {
      const update = run(new BodyTracker(), 0, 3000, { ...input, camera: 'phone', latest: sample }, (t) => simulatedFrame(64, 24, t));
      expect(update.labels[0]).toBeGreaterThan(58);
      expect(update.labels[0]).toBeLessThan(70);
      expect(update.cameraKnee).toEqual([Number.NaN, Number.NaN]);
    });
  });

  it('says after a second that nobody is seen, and returns to rest', () => {
    const tracker = new BodyTracker();
    const input: BodyInput = { ...BOARD, camera: 'phone' };
    run(tracker, 0, 1000, input, (t) => simulatedFrame(60, 20, t));
    expect(run(tracker, 1033, 600, input, () => null).note).toBe('');
    const later = run(tracker, 1700, 4000, input, () => null);
    expect(later.note).toBe(NOBODY);
    expect(later.pose[Pose.state]).toBe(BodyState.rest);
    expect(run(tracker, 5800, 100, BOARD).note).toBe('');
  });

  it('says that the simulated camera needs a board', () => {
    expect(run(new BodyTracker(), 0, 2000, { ...NOTHING, camera: 'simulated' }, () => null).note).toBe(NEEDS_BOARD);
  });

  it('waits for the first picture without a complaint, and forgets the picture of the last camera', () => {
    const tracker = new BodyTracker();
    expect(run(tracker, 0, 3000, { ...NOTHING, camera: 'phone' }).note).toBe('');
    tracker.addFrame(simulatedFrame(10, 10, 3000), 3000);
    tracker.cameraChanged();
    expect(tracker.update(3033, { ...NOTHING, camera: 'phone' }).frame).toBeNull();
  });

  it('shows a person seen from the front with the left knee on the right', () => {
    const leftIsRightOfRight = (fromFront: boolean) => {
      const update = run(new BodyTracker(), 0, 3000, { ...BOARD, fromFront });
      const view = new Float64Array(View.values);
      view.set([360, 400, 40, 48, 23, 26, 14, 60, 20, Number.NaN, Number.NaN]);
      const out = new Float64Array(Layout.values);
      libkg.figureLayout(update.body, view, out);
      const knee = (side: number) => out[Layout.legs + side * Draw.values + Draw.knee];
      expect(liveFigure(update).fromFront).toBe(fromFront);
      expect(out[Layout.front]).toBeCloseTo(fromFront ? 1 : 0, 1);
      // The angles written at the knees are the measured ones from both sides.
      expect(out[Layout.legs + Draw.angle]).toBe(60);
      return knee(0) - knee(1);
    };
    expect(leftIsRightOfRight(true)).toBeGreaterThan(15);
    // From the side it is the bent knee that is further to the front.
    expect(Math.abs(leftIsRightOfRight(false))).toBeGreaterThan(5);
  });

  it('sits down when asked', () => {
    const tracker = new BodyTracker();
    const standing = Array.from(run(tracker, 0, 1000, NOTHING).pose.subarray(0, 14));
    const update = run(tracker, 1000, 4000, { ...NOTHING, sitting: true });
    const sitting = Array.from(update.pose.subarray(0, 14));
    expect(Math.max(...sitting)).toBeGreaterThan(Math.max(...standing) + 40);
    expect(liveFigure(update).sitting).toBe(true);
  });
});
