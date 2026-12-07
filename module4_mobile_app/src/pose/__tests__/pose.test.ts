/**
 * @file pose.test.ts
 * @brief Knee and ankle angles, side selection, filters and the synthetic pose.
 */

import {
  butterworthLowpass,
  DisplaySmoother,
  OnlineButterworthFilter,
  OnlineMedianFilter,
} from '../filters';
import {
  ankleAngle,
  flexionAngle,
  measureLeg,
  SIDE_SWITCH_FRAMES,
  SideSelector,
} from '../kneeAngles';
import { decodeFrame, edgeSide, Landmark, LANDMARK_COUNT, LEG, PoseFrame } from '../landmarks';
import { gaussian, squatSkeleton, syntheticPose } from '../syntheticPose';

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

  it('gives a neutral ankle 0, dorsiflexion positive and plantarflexion negative (Module 3)', () => {
    expect(ankleAngle({ x: 0, y: 0 }, { x: 0, y: 1 }, { x: 1, y: 1 })).toBeCloseTo(0, 6);
    expect(ankleAngle({ x: 0, y: 0 }, { x: 0, y: 1 }, { x: 1, y: 2 })).toBeCloseTo(-45, 6);
    expect(ankleAngle({ x: 0, y: 0 }, { x: 0, y: 1 }, { x: 1, y: 0 })).toBeCloseTo(45, 6);
  });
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

describe('SideSelector', () => {
  it('starts with the more visible leg and switches only after a sustained margin', () => {
    const selector = new SideSelector();
    expect(selector.side).toBeNull();
    expect(selector.update(withVisibility(0.9, 0.7))).toBe('left');
    // A small advantage never switches.
    for (let i = 0; i < 50; i += 1) {
      expect(selector.update(withVisibility(0.8, 0.9))).toBe('left');
    }
    // A clear advantage switches after SIDE_SWITCH_FRAMES frames.
    for (let i = 1; i < SIDE_SWITCH_FRAMES; i += 1) {
      expect(selector.update(withVisibility(0.6, 0.95))).toBe('left');
    }
    expect(selector.update(withVisibility(0.6, 0.95))).toBe('right');
    selector.reset();
    expect(selector.side).toBeNull();
  });

  it('restarts the count when the advantage is interrupted', () => {
    const selector = new SideSelector(0.15, 3);
    selector.update(withVisibility(0.9, 0.5));
    selector.update(withVisibility(0.5, 0.9));
    selector.update(withVisibility(0.5, 0.9));
    selector.update(withVisibility(0.9, 0.5));
    selector.update(withVisibility(0.5, 0.9));
    expect(selector.side).toBe('left');
  });
});

describe('Butterworth low-pass', () => {
  it('matches scipy.signal.butter(2, 0.2) for 3 Hz at 30 Hz', () => {
    const c = butterworthLowpass(3, 30);
    expect(c.b0).toBeCloseTo(0.0674552739, 8);
    expect(c.b1).toBeCloseTo(0.1349105478, 8);
    expect(c.b2).toBeCloseTo(0.0674552739, 8);
    expect(c.a1).toBeCloseTo(-1.1429805025, 8);
    expect(c.a2).toBeCloseTo(0.4128015981, 8);
  });

  it('rejects a cutoff at or above Nyquist', () => {
    expect(() => butterworthLowpass(15, 30)).toThrow(RangeError);
    expect(() => butterworthLowpass(0, 30)).toThrow(RangeError);
  });

  it('starts at the first value without a transient and settles on steps', () => {
    const f = new OnlineButterworthFilter(3, 30);
    expect(f.update(40)).toBeCloseTo(40, 9);
    expect(f.update(40)).toBeCloseTo(40, 9);
    let y = 0;
    for (let i = 0; i < 60; i += 1) {
      y = f.update(80);
    }
    expect(y).toBeCloseTo(80, 3);
  });

  it('passes NaN through and restarts after a long gap', () => {
    const f = new OnlineButterworthFilter(3, 30, 2);
    f.update(10);
    expect(f.update(Number.NaN)).toBeNaN();
    expect(f.update(Number.NaN)).toBeNaN();
    expect(f.update(90)).toBeCloseTo(90, 9);
    f.reset();
    expect(f.update(5)).toBeCloseTo(5, 9);
  });
});

describe('OnlineMedianFilter', () => {
  it('removes a single spike and handles even windows', () => {
    const m = new OnlineMedianFilter(5);
    [10, 10, 90, 10].forEach((v) => m.update(v));
    expect(m.update(10)).toBe(10);
    const even = new OnlineMedianFilter(2);
    even.update(1);
    expect(even.update(3)).toBe(2);
  });

  it('forgets old values after a gap and rejects an empty window', () => {
    const m = new OnlineMedianFilter(5, 2);
    m.update(100);
    m.update(Number.NaN);
    m.update(Number.NaN);
    expect(m.update(1)).toBe(1);
    m.reset();
    expect(m.update(7)).toBe(7);
    expect(() => new OnlineMedianFilter(0)).toThrow(RangeError);
  });
});

describe('DisplaySmoother', () => {
  it('passes values through when off', () => {
    const s = new DisplaySmoother('off', 30);
    expect(s.update(12.3)).toBe(12.3);
    s.reset();
  });

  it('limits the cutoff below Nyquist for slow cameras', () => {
    const s = new DisplaySmoother('light', 8);
    expect(s.update(50)).toBeCloseTo(50, 9);
    s.reset();
    expect(s.update(20)).toBeCloseTo(20, 9);
  });
});
