/**
 * @file pose.test.ts
 * @brief Knee and ankle angles, side selection, filters and the synthetic pose.
 */

import { CameraPairer, EncoderHistory, LiveComparison } from '../../comparison/LiveComparison';
import { Smoothing } from '../filters';
import { flexionAngle } from '../kneeAngles';
import { decodeFrame, edgeSide, Landmark, LANDMARK_COUNT, LEG, PoseFrame, Side } from '../landmarks';
import { LegTracker, TrackerOptions } from '../LegTracker';
import { gaussian, squatSkeleton, syntheticPose } from '../syntheticPose';

const OPTIONS: TrackerOptions = { legMode: 'auto', latencyMs: 0, metricsOn: 'raw' };

const newTracker = () => new LegTracker(new CameraPairer(new EncoderHistory(), new LiveComparison()));

/** One leg of one frame, without smoothing. */
const measureLeg = (f: PoseFrame, side: Side) => newTracker().process(f, { ...OPTIONS, legMode: side });

const frame = (left: number, right: number, farVisibility = 0.8): PoseFrame => (
  syntheticPose(left, right, { timestampMs: 0, farVisibility })
);

/** A frame whose legs have the given mean visibilities. */
const withVisibility = (left: number, right: number): PoseFrame => {
  const f = frame(30, 30);
  (['left', 'right'] as const).forEach((side) => {
    const v = side === 'left' ? left : right;
    [LEG[side].hip, LEG[side].knee, LEG[side].ankle].forEach((i) => {
      f.image[i] = { ...f.image[i], visibility: v };
    });
  });
  return f;
};

describe('flexionAngle', () => {
  it('is 0 for a straight leg and 90 for a right angle', () => {
    expect(flexionAngle({ x: 0, y: 0 }, { x: 0, y: 1 }, { x: 0, y: 2 })).toBeCloseTo(0, 6);
    expect(flexionAngle({ x: 0, y: 0 }, { x: 0, y: 1 }, { x: 1, y: 1 })).toBeCloseTo(90, 6);
    expect(flexionAngle({ x: 0, y: 0 }, { x: 0, y: 1 }, { x: 1, y: 1 + Math.sqrt(3) })).toBeCloseTo(30, 6);
  });

  it('is NaN for a zero-length segment', () => {
    expect(flexionAngle({ x: 0, y: 0 }, { x: 0, y: 0 }, { x: 1, y: 1 })).toBeNaN();
  });
});

describe('ankle angle', () => {
  it.each([[1, 1, 0], [1, 2, -45], [1, 0, 45]])(
    'with the toes at (%d, %d): neutral is 0, dorsiflexion positive, plantarflexion negative',
    (x, y, expected) => {
      const f = { ...frame(0, 0), width: 1, height: 1 };
      const at = (px: number, py: number) => ({ x: px, y: py, z: 0, visibility: 1 });
      f.image = [...f.image];
      f.image[LEG.left.hip] = at(0, -1);
      f.image[LEG.left.knee] = at(0, 0);
      f.image[LEG.left.ankle] = at(0, 1);
      f.image[LEG.left.foot] = at(x, y);
      expect(measureLeg(f, 'left').ankle).toBeCloseTo(expected, 6);
    },
  );
});

describe('synthetic pose', () => {
  it.each([[0, 0], [45, 20], [90, 60], [130, 110]])('measures back the knee angles %d / %d', (left, right) => {
    const f = frame(left, right);
    expect(f.image).toHaveLength(LANDMARK_COUNT);
    expect(measureLeg(f, 'left').knee).toBeCloseTo(left, 4);
    expect(measureLeg(f, 'right').knee).toBeCloseTo(right, 4);
  });

  it('keeps the feet on the ground and the pelvis above the knees', () => {
    const j = squatSkeleton(90, 90);
    expect(j.leftAnkle.y).toBeGreaterThan(0);
    expect(j.leftHip.y).toBeGreaterThan(j.leftKnee.y);
    // Out-of-range angles are clamped rather than producing a broken body.
    const clamped = squatSkeleton(Number.NaN, 400);
    expect(Object.values(clamped).every((p) => Number.isFinite(p.x) && Number.isFinite(p.y))).toBe(true);
  });

  it('marks the far leg invalid when it is hidden', () => {
    const f = frame(60, 60, 0.3);
    expect(measureLeg(f, 'right')).toMatchObject({ valid: false });
    expect(measureLeg(f, 'right').knee).toBeNaN();
    expect(measureLeg(f, 'left').valid).toBe(true);
    expect(Number.isFinite(measureLeg(f, 'left').ankle)).toBe(true);
  });

  it('produces bounded noise with a deterministic source', () => {
    expect(gaussian(() => 0.5)).toBeCloseTo(0, 9);
    expect(Math.abs(gaussian(() => 1))).toBeCloseTo(2 * Math.sqrt(3), 9);
  });
});

describe('decodeFrame', () => {
  it('decodes the compact message of the camera page', () => {
    const lm = Array.from({ length: LANDMARK_COUNT * 4 }, (_, i) => i / 1000);
    const wl = Array.from({ length: LANDMARK_COUNT * 3 }, (_, i) => -i);
    const f = decodeFrame({ t: 5, w: 640, h: 480, lm, wl });
    expect(f?.image[1]).toEqual({ x: 0.004, y: 0.005, z: 0.006, visibility: 0.007 });
    expect(f?.world?.[2]).toEqual({ x: -6, y: -7, z: -8 });
    expect(f?.source).toBe('camera');
  });

  it('drops malformed frames and keeps frames without world landmarks', () => {
    expect(decodeFrame({ t: 'x', w: 1, h: 1, lm: [] })).toBeNull();
    expect(decodeFrame({ t: 1, w: 1, h: 1, lm: [1, 2] })).toBeNull();
    const lm = new Array(LANDMARK_COUNT * 4).fill(0.5);
    expect(decodeFrame({ t: 1, w: 1, h: 1, lm })?.world).toBeNull();
  });

  it('tells which side an edge belongs to', () => {
    expect(edgeSide(Landmark.leftHip, Landmark.leftKnee)).toBe('left');
    expect(edgeSide(Landmark.rightKnee, Landmark.rightAnkle)).toBe('right');
    expect(edgeSide(Landmark.leftHip, Landmark.rightHip)).toBe('center');
  });
});

describe('LegTracker', () => {
  const SWITCH_FRAMES = 15;

  /** The leg chosen automatically for each frame. */
  const sideOf = (tracker: LegTracker, left: number, right: number) => (
    tracker.process(withVisibility(left, right), OPTIONS).side
  );

  it('starts with the more visible leg and switches only after a sustained margin', () => {
    const tracker = newTracker();
    expect(sideOf(tracker, 0.9, 0.7)).toBe('left');
    // A small advantage never switches.
    for (let i = 0; i < 50; i += 1) {
      expect(sideOf(tracker, 0.8, 0.9)).toBe('left');
    }
    // A clear advantage switches after 15 frames.
    for (let i = 1; i < SWITCH_FRAMES; i += 1) {
      expect(sideOf(tracker, 0.6, 0.95)).toBe('left');
    }
    expect(sideOf(tracker, 0.6, 0.95)).toBe('right');
    tracker.reset();
    expect(sideOf(tracker, 0.8, 0.8)).toBe('left');
  });

  it('restarts the count when the advantage is interrupted', () => {
    const tracker = newTracker();
    sideOf(tracker, 0.9, 0.5);
    for (let i = 1; i < SWITCH_FRAMES; i += 1) {
      sideOf(tracker, 0.5, 0.9);
    }
    sideOf(tracker, 0.9, 0.5);
    expect(sideOf(tracker, 0.5, 0.9)).toBe('left');
  });

  it('reports a change of the leg once', () => {
    const tracker = newTracker();
    const changed = (legMode: Side) => tracker.process(frame(30, 60), { ...OPTIONS, legMode }).changed;
    expect(['left', 'left', 'right', 'right', 'left'].map((side) => changed(side as Side)))
      .toEqual([true, false, true, false, true]);
    tracker.reset();
    expect(changed('left')).toBe(true);
  });

  it('queues the raw or the smoothed angle at the frame time minus the latency', () => {
    const angles = [40, 80].map((knee) => syntheticPose(knee, 0, { timestampMs: 1000 + knee, farVisibility: 0.8 }));
    const paired = (metricsOn: 'raw' | 'smoothed') => {
      const pairer = new CameraPairer(new EncoderHistory(), new LiveComparison());
      const tracker = new LegTracker(pairer);
      tracker.setSmoothing('strong', 30);
      const last = angles.map((f) => tracker.process(f, { legMode: 'left', latencyMs: 40, metricsOn }))[1];
      const pairs = pairer.process(5000);
      expect(pairs.map((p) => p.t)).toEqual([1000, 1040]);
      return { camera: pairs[1].camera, last };
    };
    const raw = paired('raw');
    expect(raw.camera).toBe(raw.last.knee);
    const smoothed = paired('smoothed');
    expect(smoothed.camera).toBe(smoothed.last.kneeSmooth);
    expect(smoothed.camera).toBeLessThan(raw.camera - 10);
  });
});

describe('smoothing', () => {
  /** Runs knee angles through one smoothing level. */
  const smooth = (level: Smoothing, hz: number, knees: number[]) => {
    const tracker = newTracker();
    tracker.setSmoothing(level, hz);
    return knees.map((knee) => (
      tracker.process(Number.isNaN(knee) ? withVisibility(0, 0) : frame(knee, 0), { ...OPTIONS, legMode: 'left' })
    ));
  };

  it('passes values through when off', () => {
    smooth('off', 30, [12.3, 90, 5]).forEach((m) => expect(m.kneeSmooth).toBe(m.knee));
  });

  it('starts at the first value without a transient and settles on steps', () => {
    const out = smooth('medium', 30, [40, 40, ...new Array(60).fill(80)]).map((m) => m.kneeSmooth);
    expect(out[0]).toBeCloseTo(40, 4);
    expect(out[1]).toBeCloseTo(40, 4);
    expect(out[4]).toBeLessThan(70);
    expect(out[61]).toBeCloseTo(80, 3);
  });

  it('removes a single spike', () => {
    smooth('light', 30, [10, 10, 10, 90, 10, 10]).forEach((m) => expect(m.kneeSmooth).toBeCloseTo(10, 4));
  });

  it('passes NaN through and restarts after a long gap', () => {
    const out = smooth('medium', 30, [10, NaN, 10, NaN, NaN, NaN, NaN, NaN, 90]).map((m) => m.kneeSmooth);
    expect(out[1]).toBeNaN();
    expect(out[2]).toBeCloseTo(10, 4);
    expect(out[8]).toBeCloseTo(90, 4);
  });

  it('limits the cutoff below Nyquist for slow cameras', () => {
    expect(smooth('light', 8, [50])[0].kneeSmooth).toBeCloseTo(50, 4);
  });
});
