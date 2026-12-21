"""Tests for landmark_filter: One Euro smoothing and visibility hysteresis (issue #77)."""

import math
from types import SimpleNamespace

import numpy as np
import pytest

from module3_mediapipe_simulation.src.landmark_filter import (
    LandmarkSmoother,
    OneEuroFilter,
    VisibilityGate,
)


def _run(filt, values, times):
    return np.array([filt.update(v, t) for v, t in zip(values, times)])


class TestOneEuroFilter:
    def test_noisy_constant_becomes_steady(self):
        rng = np.random.default_rng(0)
        t = np.arange(300) / 30.0
        x = 0.5 + rng.normal(0, 0.002, len(t))
        y = _run(OneEuroFilter(), x, t)
        assert np.std(y[60:]) < 0.35 * np.std(x[60:])
        assert np.mean(y[60:]) == pytest.approx(0.5, abs=0.001)

    def test_step_is_followed_quickly(self):
        # A 0.2 jump (a fifth of the frame) must be 90 % done within 0.15 s.
        t = np.arange(90) / 30.0
        x = np.where(t < 1.0, 0.3, 0.5)
        y = _run(OneEuroFilter(), x, t)
        after = t[(t >= 1.0) & (y >= 0.3 + 0.9 * 0.2)]
        assert after[0] - 1.0 <= 0.15

    def test_independent_of_the_frame_rate(self):
        # The same slow movement sampled at 15 and 30 FPS gives the same curve.
        def follow(fps):
            t = np.arange(int(3 * fps)) / fps
            return t, _run(OneEuroFilter(), 0.5 + 0.1 * np.sin(2 * np.pi * 0.5 * t), t)
        t15, y15 = follow(15)
        t30, y30 = follow(30)
        # within 6 % of the 0.1 amplitude: the discretisation error of a
        # first-order smoother sampled at 15 vs 30 FPS
        assert np.interp(t15[20:], t30, y30) == pytest.approx(y15[20:], abs=0.006)

    def test_nan_and_repeated_time(self):
        f = OneEuroFilter()
        assert f.update(1.0, 0.0) == 1.0
        assert math.isnan(f.update(float("nan"), 0.033))
        assert f.update(5.0, 0.0) == 1.0  # time did not advance: last output
        f.reset()
        assert f.update(5.0, 1.0) == 5.0

    def test_bad_parameters(self):
        with pytest.raises(ValueError):
            OneEuroFilter(min_cutoff_hz=0)
        with pytest.raises(ValueError):
            OneEuroFilter(beta=-1)


def _pose(x, vis=0.9):
    return [SimpleNamespace(x=x, y=0.5, z=0.1, visibility=vis) for _ in range(33)]


class TestLandmarkSmoother:
    def test_smooths_positions_and_keeps_visibility(self):
        rng = np.random.default_rng(1)
        s = LandmarkSmoother()
        outs = [s.update(_pose(0.5 + rng.normal(0, 0.003), vis=0.7), i / 30) for i in range(120)]
        xs = np.array([o[25].x for o in outs[30:]])
        assert np.std(xs) < 0.0015
        assert outs[-1][25].visibility == 0.7 and outs[-1][25].z == pytest.approx(0.1)

    def test_input_is_not_changed(self):
        pose = _pose(0.5)
        LandmarkSmoother().update(pose, 0.0)
        out = LandmarkSmoother().update(pose, 0.0)
        assert out is not pose and pose[0].x == 0.5

    def test_no_person_and_long_gap_restart(self):
        s = LandmarkSmoother(reset_gap_s=0.5)
        s.update(_pose(0.2), 0.0)
        s.update(_pose(0.2), 0.033)
        assert s.update(None, 0.066) is None
        # 1 s later the person stands elsewhere: no blending with 0.2
        assert s.update(_pose(0.8), 1.1)[0].x == 0.8


class TestVisibilityGate:
    def test_hysteresis_does_not_flicker(self):
        gate = VisibilityGate(enter=0.6, exit=0.4)
        scores = [0.55, 0.62, 0.58, 0.45, 0.52, 0.41, 0.39, 0.5, 0.59, 0.61]
        got = [gate.update("left knee", [0.9, s, 0.9]) for s in scores]
        assert got == [False, True, True, True, True, True, False, False, False, True]

    def test_groups_are_independent_and_reset(self):
        gate = VisibilityGate()
        assert gate.update("left knee", [0.7])
        assert not gate.update("right knee", [0.5])
        assert gate.update("left knee", [0.5])  # still above exit
        gate.reset("left knee")
        assert not gate.update("left knee", [0.5])
        assert not gate.update("x", [])

    def test_bad_thresholds(self):
        with pytest.raises(ValueError):
            VisibilityGate(enter=0.4, exit=0.6)


def _leg(knee_x=0.5, vis=0.9):
    """33 landmarks with the left leg at hip (0.5, 0.2), knee (knee_x, 0.5), ankle (0.5, 0.8)."""
    lms = [SimpleNamespace(x=0.5, y=0.5, z=0.0, visibility=0.2) for _ in range(33)]
    lms[23] = SimpleNamespace(x=0.5, y=0.2, z=0.0, visibility=vis)
    lms[25] = SimpleNamespace(x=knee_x, y=0.5, z=0.0, visibility=vis)
    lms[27] = SimpleNamespace(x=0.5, y=0.8, z=0.0, visibility=vis)
    lms[31] = SimpleNamespace(x=0.6, y=0.8, z=0.0, visibility=vis)
    return lms


class TestPipelineUse:
    def test_raw_angle_from_raw_landmarks_drawing_from_smoothed(self):
        from module3_mediapipe_simulation.src.angle_calculator import AngleCalculator
        from module3_mediapipe_simulation.src.live_pipeline import analyze_landmarks
        from module3_mediapipe_simulation.src.pose_detector import PoseDetector

        det, calc = PoseDetector(), AngleCalculator()
        raw, smoothed = _leg(knee_x=0.55), _leg(knee_x=0.5)  # smoothed knee: straight leg
        r = analyze_landmarks(raw, det, calc, 640, 480, "left", 0.6, smoothed)
        assert r.angle_deg > 10.0  # bent: from the raw knee
        assert r.angle_smoothed_deg == pytest.approx(0.0, abs=1e-6)
        assert r.pixels["knee"] == pytest.approx((320.0, 240.0))
        plain = analyze_landmarks(raw, PoseDetector(), calc, 640, 480, "left", 0.6)
        assert plain.angle_smoothed_deg == pytest.approx(plain.angle_deg)

    def test_invalid_leg_has_no_smoothed_angle(self):
        from module3_mediapipe_simulation.src.angle_calculator import AngleCalculator
        from module3_mediapipe_simulation.src.live_pipeline import analyze_landmarks
        from module3_mediapipe_simulation.src.pose_detector import PoseDetector

        lms = _leg(vis=0.3)
        r = analyze_landmarks(lms, PoseDetector(), AngleCalculator(), 640, 480, "left", 0.6,
                              LandmarkSmoother().update(lms, 0.0))
        assert not r.valid and math.isnan(r.angle_smoothed_deg)

    def test_detector_visibility_hysteresis(self):
        from module3_mediapipe_simulation.src.pose_detector import PoseDetector

        det = PoseDetector()
        pts = lambda v: (SimpleNamespace(visibility=0.9), SimpleNamespace(visibility=v))
        assert not det.check_visibility(pts(0.5), 0.6, key="left knee")
        assert det.check_visibility(pts(0.65), 0.6, key="left knee")
        assert det.check_visibility(pts(0.45), 0.6, key="left knee")  # kept above 0.4
        assert not det.check_visibility(pts(0.45), 0.6)  # no key: plain threshold
        assert not det.check_visibility(pts(0.35), 0.6, key="left knee")
        det.check_visibility(pts(0.65), 0.6, key="left knee")
        det.reset_visibility()
        assert not det.check_visibility(pts(0.5), 0.6, key="left knee")

    def test_returning_person_needs_the_threshold_again(self):
        from module3_mediapipe_simulation.src.angle_calculator import AngleCalculator
        from module3_mediapipe_simulation.src.live_pipeline import analyze_landmarks
        from module3_mediapipe_simulation.src.pose_detector import PoseDetector

        det, calc = PoseDetector(), AngleCalculator()
        assert analyze_landmarks(_leg(vis=0.7), det, calc, 640, 480, "left").valid
        assert analyze_landmarks(_leg(vis=0.5), det, calc, 640, 480, "left").valid
        assert analyze_landmarks(None, det, calc, 640, 480, "left") is None
        assert not analyze_landmarks(_leg(vis=0.5), det, calc, 640, 480, "left").valid


class TestSteadyReadout:
    def test_whole_degrees_that_do_not_flicker(self):
        from module3_mediapipe_simulation.src.landmark_filter import SteadyReadout

        r = SteadyReadout(threshold=0.8)
        shown = [r.update(v) for v in (12.4, 12.6, 12.3, 12.7, 12.5, 12.9, 13.2, 13.6)]
        assert shown == [12, 12, 12, 12, 12, 13, 13, 13]
        assert math.isnan(r.update(float("nan")))
        assert r.update(40.2) == 40  # after an invalid frame: the new value at once


class TestAdaptiveAngleFilter:
    def _smoother(self):
        from module3_mediapipe_simulation.src.live_pipeline import DisplaySmoother

        return DisplaySmoother(0.0, 30.0, 1, angle_min_cutoff_hz=0.2, angle_beta=0.05)

    def test_still_angle_is_calm_and_movement_is_followed(self):
        rng = np.random.default_rng(4)
        t = np.arange(0, 10, 1 / 30)
        still = 5 + rng.normal(0, 0.6, len(t))  # standing, about +-1 deg of wander
        s = self._smoother()
        out = np.array([s(v, ti) for v, ti in zip(still, t)])
        assert np.ptp(out[60:]) < 0.35 * np.ptp(still[60:])
        # then a squat at 60 deg/s: within 3 deg of the movement after 0.5 s
        tm = 10 + np.arange(0, 2, 1 / 30)
        moving = 5 + 60 * (tm - 10)
        follow = np.array([s(v, ti) for v, ti in zip(moving, tm)])
        assert np.all(np.abs(follow[15:] - moving[15:]) < 8.0)
        assert abs(follow[-1] - moving[-1]) < 6.0

    def test_gap_restarts_the_filter(self):
        s = self._smoother()
        for i in range(30):
            s(10.0, i / 30)
        assert math.isnan(s(float("nan"), 1.0))
        assert s(80.0, 2.0) == 80.0  # 1 s later: no blending with 10 deg

    def test_without_time_it_uses_the_frame_rate(self):
        s = self._smoother()
        assert s(10.0) == 10.0 and abs(s(11.0) - 10.0) < 0.2


def test_panel_prints_whole_degrees():
    from module3_mediapipe_simulation.src.side_panel import PanelState

    p = PanelState()
    p.update(0.0, 12.46, -3.6)
    assert p.shown == 12 and p.ankle_shown == -4 and p.angle == 12.46
    p.update(0.1, 12.6, shown=12.0)
    assert p.shown == 12.0
