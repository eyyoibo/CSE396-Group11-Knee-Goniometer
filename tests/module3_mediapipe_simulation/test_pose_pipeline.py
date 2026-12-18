"""
Unit Tests for the Module 3 pose pipeline (no camera, no model needed).

Covers pixel conversion, camera-facing side selection, landmark extraction,
the causal online filter and analyze_landmarks() with fake landmarks.
"""

import math
import sys
from types import SimpleNamespace

import numpy as np
import pytest

from module3_mediapipe_simulation.src.angle_calculator import (
    AngleCalculator,
    OnlineButterworthFilter,
)
from module3_mediapipe_simulation.src.live_pipeline import FpsMeter, analyze_landmarks
from module3_mediapipe_simulation.src.pose_detector import (
    LandmarkPoint,
    PoseDetector,
    to_pixels,
)
from module3_mediapipe_simulation.src.pose_stream import landmarks_as_tuples


def make_landmarks(points=None, default_vis=0.9):
    """33 fake normalized landmarks; ``points`` maps index -> (x, y, vis)."""
    lms = [SimpleNamespace(x=0.5, y=0.5, visibility=default_vis) for _ in range(33)]
    for idx, (x, y, vis) in (points or {}).items():
        lms[idx] = SimpleNamespace(x=x, y=y, visibility=vis)
    return lms


def leg(side, hip, knee, ankle, vis=0.95):
    base = {"left": (23, 25, 27), "right": (24, 26, 28)}[side]
    return {base[0]: (*hip, vis), base[1]: (*knee, vis), base[2]: (*ankle, vis)}


class TestPixelConversion:
    def test_to_pixels_scales_each_axis(self):
        assert to_pixels(LandmarkPoint(0.5, 0.25, 1.0), 1920, 1080) == (960.0, 270.0)

    def test_angle_must_use_pixels_on_non_square_frame(self):
        # Hip straight above the knee, ankle 45 deg off in PIXEL space on a 16:9 frame.
        calc = AngleCalculator()
        w, h = 1920, 1080
        hip, knee = LandmarkPoint(0.5, 0.2, 1), LandmarkPoint(0.5, 0.5, 1)
        ankle = LandmarkPoint(0.5 + 300 / w, 0.5 + 300 / h, 1)
        px = calc.compute_angle(to_pixels(hip, w, h), to_pixels(knee, w, h), to_pixels(ankle, w, h))
        norm = calc.compute_angle((hip.x, hip.y), (knee.x, knee.y), (ankle.x, ankle.y))
        assert px == pytest.approx(45.0, abs=0.01)
        assert abs(norm - px) > 5.0  # normalized coordinates give a wrong angle


class TestPoseDetectorHelpers:
    def test_get_knee_landmarks_picks_correct_indices(self):
        lms = make_landmarks(leg("right", (0.1, 0.2), (0.3, 0.4), (0.5, 0.6)))
        hip, knee, ankle = PoseDetector().get_knee_landmarks(lms, "right")
        assert (hip.x, knee.x, ankle.x) == (0.1, 0.3, 0.5)

    def test_missing_visibility_becomes_zero(self):
        lms = make_landmarks()
        lms[25] = SimpleNamespace(x=0.1, y=0.1, visibility=None)
        _, knee, _ = PoseDetector().get_knee_landmarks(lms, "left")
        assert knee.visibility == 0.0

    def test_invalid_side_raises(self):
        with pytest.raises(ValueError):
            PoseDetector().get_knee_landmarks(make_landmarks(), "middle")

    def test_foot_index(self):
        lms = make_landmarks({32: (0.7, 0.9, 0.8)})
        assert PoseDetector().get_foot_index_landmark(lms, "right").x == 0.7

    def test_select_side_by_visibility(self):
        det = PoseDetector()
        lms = make_landmarks({**leg("left", (0, 0), (0, 0), (0, 0), 0.95),
                              **leg("right", (0, 0), (0, 0), (0, 0), 0.40)})
        assert det.select_camera_facing_side(lms) == "left"

    def test_side_hysteresis(self):
        det = PoseDetector(side_switch_margin=0.1, side_switch_frames=1)
        first = make_landmarks({**leg("left", (0, 0), (0, 0), (0, 0), 0.9),
                                **leg("right", (0, 0), (0, 0), (0, 0), 0.5)})
        assert det.select_camera_facing_side(first) == "left"
        slightly = make_landmarks({**leg("left", (0, 0), (0, 0), (0, 0), 0.80),
                                   **leg("right", (0, 0), (0, 0), (0, 0), 0.85)})
        assert det.select_camera_facing_side(slightly) == "left"  # within margin
        clearly = make_landmarks({**leg("left", (0, 0), (0, 0), (0, 0), 0.5),
                                  **leg("right", (0, 0), (0, 0), (0, 0), 0.9)})
        assert det.select_camera_facing_side(clearly) == "right"

    def test_side_switch_needs_consecutive_frames(self):
        det = PoseDetector(side_switch_margin=0.1, side_switch_frames=3)
        left = make_landmarks({**leg("left", (0, 0), (0, 0), (0, 0), 0.9),
                               **leg("right", (0, 0), (0, 0), (0, 0), 0.5)})
        right = make_landmarks({**leg("left", (0, 0), (0, 0), (0, 0), 0.5),
                                **leg("right", (0, 0), (0, 0), (0, 0), 0.9)})
        assert det.select_camera_facing_side(left) == "left"
        # two noisy frames, then back: no switch
        assert det.select_camera_facing_side(right) == "left"
        assert det.select_camera_facing_side(right) == "left"
        assert det.select_camera_facing_side(left) == "left"
        # three in a row: switch
        for _ in range(2):
            assert det.select_camera_facing_side(right) == "left"
        assert det.select_camera_facing_side(right) == "right"

    def test_missing_model_gives_clear_error(self, tmp_path):
        det = PoseDetector(model_path=str(tmp_path / "missing.task"))
        with pytest.raises(FileNotFoundError, match="download_pose_model"):
            det._ensure_landmarker()


class TestOnlineFilter:
    def test_constant_input_is_unchanged(self):
        f = OnlineButterworthFilter()
        outs = [f.update(42.0) for _ in range(20)]
        assert outs == pytest.approx([42.0] * 20, abs=1e-9)

    def test_matches_scipy_lfilter(self):
        from scipy.signal import butter, lfilter, lfilter_zi

        rng = np.random.default_rng(0)
        x = 30 + 10 * np.sin(np.arange(200) / 10) + rng.normal(0, 2, 200)
        b, a = butter(2, 6.0 / 15.0)
        expected, _ = lfilter(b, a, x, zi=lfilter_zi(b, a) * x[0])
        f = OnlineButterworthFilter()
        got = np.array([f.update(v) for v in x])
        assert got == pytest.approx(expected, abs=1e-9)

    def test_reduces_noise(self):
        rng = np.random.default_rng(1)
        x = 45 + rng.normal(0, 3, 300)
        f = OnlineButterworthFilter()
        y = np.array([f.update(v) for v in x])
        assert np.std(y[30:]) < 0.6 * np.std(x[30:])

    def test_nan_passes_through_and_resets_after_gap(self):
        f = OnlineButterworthFilter(reset_after_gap=3)
        for _ in range(10):
            f.update(10.0)
        assert math.isnan(f.update(float("nan")))
        assert f.update(10.0) == pytest.approx(10.0)  # short gap: state kept
        for _ in range(3):
            f.update(float("nan"))
        assert f.update(90.0) == pytest.approx(90.0)  # long gap: re-initialised

    def test_invalid_cutoff(self):
        with pytest.raises(ValueError):
            OnlineButterworthFilter(cutoff_hz=20.0, fs=30.0)


class TestAnalyzeLandmarks:
    W, H = 1280, 720

    def _bent_left_leg(self, vis=0.95):
        # Hip above knee, ankle horizontally in front in pixel space -> 90 deg flexion.
        return make_landmarks(
            {**leg("left", (0.5, 0.2), (0.5, 0.5), (0.5 + 200 / self.W, 0.5), vis),
             **leg("right", (0.4, 0.2), (0.4, 0.5), (0.4, 0.8), 0.3)}
        )

    def test_none_landmarks(self):
        assert analyze_landmarks(None, PoseDetector(), AngleCalculator(), self.W, self.H) is None

    def test_auto_side_and_angle(self):
        r = analyze_landmarks(
            self._bent_left_leg(), PoseDetector(), AngleCalculator(), self.W, self.H
        )
        assert r.side == "left" and r.valid
        assert r.angle_deg == pytest.approx(90.0, abs=0.01)
        assert r.pixels["knee"] == pytest.approx((640.0, 360.0))

    def test_forced_side(self):
        r = analyze_landmarks(self._bent_left_leg(), PoseDetector(), AngleCalculator(),
                              self.W, self.H, side="right")
        assert r.side == "right" and not r.valid  # right leg visibility 0.3 < 0.6
        assert math.isnan(r.angle_deg)

    def test_low_visibility_is_invalid(self):
        r = analyze_landmarks(self._bent_left_leg(vis=0.5), PoseDetector(), AngleCalculator(),
                              self.W, self.H, side="left")
        assert not r.valid and math.isnan(r.angle_deg)
        assert r.visibility == pytest.approx(0.5)


def test_fps_meter():
    m = FpsMeter(window=5)
    vals = [m.tick(t / 30.0) for t in range(5)]
    assert vals[0] == 0.0
    assert vals[-1] == pytest.approx(30.0)


class TestAnkleAngle:
    calc = AngleCalculator()

    def test_neutral_foot_is_zero(self):
        # shank vertical, foot horizontal forward
        assert self.calc.compute_ankle_angle((0, 0), (0, 100), (50, 100)) == pytest.approx(0.0)

    def test_dorsiflexion_positive(self):
        # toes 20 deg up towards the shin
        foot = (50 * np.cos(np.radians(20)), 100 - 50 * np.sin(np.radians(20)))
        assert self.calc.compute_ankle_angle((0, 0), (0, 100), foot) == pytest.approx(20.0)

    def test_plantarflexion_negative(self):
        foot = (50 * np.cos(np.radians(30)), 100 + 50 * np.sin(np.radians(30)))
        assert self.calc.compute_ankle_angle((0, 0), (0, 100), foot) == pytest.approx(-30.0)

    def test_degenerate_is_nan(self):
        assert math.isnan(self.calc.compute_ankle_angle((0, 0), (0, 100), (0, 100)))

    def test_analyze_landmarks_reports_ankle(self):
        W, H = 1280, 720
        lms = make_landmarks({
            23: (0.5, 0.2, 0.95), 25: (0.5, 0.5, 0.95), 27: (0.5, 0.8, 0.95),
            31: (0.5 + 100 / W, 0.8, 0.95),
            24: (0.4, 0.2, 0.3), 26: (0.4, 0.5, 0.3), 28: (0.4, 0.8, 0.3),
        })
        r = analyze_landmarks(lms, PoseDetector(), AngleCalculator(), W, H)
        assert r.side == "left" and r.ankle_valid
        assert r.ankle_deg == pytest.approx(0.0, abs=0.01)
        assert r.pixels["foot"] == pytest.approx((740.0, 576.0))

    def test_hidden_foot_makes_only_ankle_invalid(self):
        W, H = 1280, 720
        lms = make_landmarks({
            23: (0.5, 0.2, 0.95), 25: (0.5, 0.5, 0.95), 27: (0.5, 0.8, 0.95),
            31: (0.55, 0.8, 0.2),
            24: (0.4, 0.2, 0.3), 26: (0.4, 0.5, 0.3), 28: (0.4, 0.8, 0.3),
        })
        r = analyze_landmarks(lms, PoseDetector(), AngleCalculator(), W, H, side="left")
        assert r.valid and not r.ankle_valid and math.isnan(r.ankle_deg)


class TestMedianFilter:
    def test_removes_single_frame_spike(self):
        from module3_mediapipe_simulation.src.angle_calculator import OnlineMedianFilter
        f = OnlineMedianFilter(window=5)
        out = [f.update(v) for v in [40, 41, 40, 95, 41, 40, 41]]
        assert max(out) <= 41.0

    def test_nan_skipped_and_gap_resets(self):
        from module3_mediapipe_simulation.src.angle_calculator import OnlineMedianFilter
        f = OnlineMedianFilter(window=3, reset_after_gap=2)
        f.update(10.0)
        f.update(10.0)
        assert math.isnan(f.update(float("nan")))
        assert f.update(12.0) == pytest.approx(10.0)  # short gap: history kept
        f.update(float("nan"))
        f.update(float("nan"))
        assert f.update(50.0) == pytest.approx(50.0)  # long gap: history cleared

    def test_invalid_window(self):
        from module3_mediapipe_simulation.src.angle_calculator import OnlineMedianFilter
        with pytest.raises(ValueError):
            OnlineMedianFilter(window=0)


class TestLandmarksAsTuples:
    def test_none_means_nobody_found(self):
        assert landmarks_as_tuples(None) is None

    def test_keeps_all_33_points_with_depth_and_visibility(self):
        lms = [SimpleNamespace(x=0.1 * i, y=0.2, z=-0.3, visibility=0.8) for i in range(33)]
        out = landmarks_as_tuples(lms)
        assert len(out) == 33
        assert out[5] == pytest.approx((0.5, 0.2, -0.3, 0.8))

    def test_missing_depth_and_visibility_become_zero(self):
        out = landmarks_as_tuples([SimpleNamespace(x=0.4, y=0.6, visibility=None)])
        assert out == [(0.4, 0.6, 0.0, 0.0)]


class TestWorldLandmarks:
    """``PoseDetector`` keeps the metric world landmarks next to the normalized ones."""

    @staticmethod
    def _detector(result):
        from module3_mediapipe_simulation.src.pose_detector import PoseDetector
        det = PoseDetector()
        det._landmarker = SimpleNamespace(detect_for_video=lambda image, ts: result)
        return det

    def test_world_landmarks_are_stored_and_return_value_is_unchanged(self):
        np = pytest.importorskip("numpy")
        pytest.importorskip("cv2")
        pytest.importorskip("mediapipe")
        norm = [SimpleNamespace(x=0.5, y=0.5, z=0.0, visibility=1.0)] * 33
        world = [SimpleNamespace(x=0.1, y=-0.2, z=0.3, visibility=0.9)] * 33
        det = self._detector(SimpleNamespace(pose_landmarks=[norm], pose_world_landmarks=[world]))
        frame = np.zeros((8, 8, 3), np.uint8)
        assert det.detect_landmarks(frame, 0) is norm
        assert det.last_world_landmarks is world

    def test_no_person_clears_the_world_landmarks(self):
        np = pytest.importorskip("numpy")
        pytest.importorskip("cv2")
        pytest.importorskip("mediapipe")
        det = self._detector(SimpleNamespace(pose_landmarks=[], pose_world_landmarks=[]))
        det.last_world_landmarks = ["stale"]
        assert det.detect_landmarks(np.zeros((8, 8, 3), np.uint8), 0) is None
        assert det.last_world_landmarks is None


class TestCaptureBackends:
    def test_windows_tries_media_foundation_then_directshow(self, monkeypatch):
        cv2 = pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src import camera_capture

        monkeypatch.setattr(sys, "platform", "win32")
        assert camera_capture._backends() == [cv2.CAP_MSMF, cv2.CAP_DSHOW]

    @pytest.mark.parametrize("platform", ["linux", "darwin"])
    def test_other_systems_use_the_default_backend(self, monkeypatch, platform):
        cv2 = pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src import camera_capture

        monkeypatch.setattr(sys, "platform", platform)
        assert camera_capture._backends() == [cv2.CAP_ANY]

    def test_hanging_open_falls_back_to_the_next_backend(self, monkeypatch):
        import threading
        import time
        cv2 = pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src import camera_capture

        released = threading.Event()

        class Cap:
            def __init__(self, index, api):
                self.api = api
                if api == 1:
                    time.sleep(0.3)  # the "hanging" driver

            def isOpened(self):
                return True

            def read(self):
                return True, np.full((48, 64, 3), 120, np.uint8)

            def get(self, prop):
                return 30.0

            def getBackendName(self):
                return "B" if self.api == 2 else "A"

            def release(self):
                if self.api == 1:
                    released.set()

        np = pytest.importorskip("numpy")
        monkeypatch.setattr(cv2, "VideoCapture", Cap)
        monkeypatch.setattr(camera_capture, "_backends", lambda: [1, 2])
        monkeypatch.setattr(camera_capture, "OPEN_TIMEOUT_S", 0.05)
        monkeypatch.setattr(camera_capture._open_capture, "__defaults__", (0.05,))
        assert camera_capture.probe_camera(0) == (64, 48, 30.0, "B", 120.0)
        assert released.wait(1.0)  # the late capture did not keep the camera

    def test_dark_camera_is_labelled(self, monkeypatch):
        from module3_mediapipe_simulation.src import camera_capture

        monkeypatch.setattr(camera_capture, "probe_camera",
                            lambda i: (1280, 720, 30.0, "DSHOW", 5.0) if i == 1 else None)
        assert camera_capture.list_cameras(2) == [
            (1, "Camera 1 - 1280x720 @ 30 FPS (DSHOW) - dark image: lens covered?")]


class TestProbeBrightness:
    @staticmethod
    def _driver(levels):
        np = pytest.importorskip("numpy")

        class Cap:
            def __init__(self, index, api):
                self.levels = iter(levels)

            def isOpened(self):
                return True

            def read(self):
                return True, np.full((8, 8, 3), next(self.levels, levels[-1]), np.uint8)

            def get(self, prop):
                return 30.0

            def getBackendName(self):
                return "X"

            def release(self):
                pass
        return Cap

    def test_black_first_frames_are_not_called_dark(self, monkeypatch):
        cv2 = pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src import camera_capture

        # Auto-exposure starting: black, then the real picture.
        monkeypatch.setattr(cv2, "VideoCapture", self._driver([0, 0, 2, 5, 40, 90]))
        monkeypatch.setattr(camera_capture, "_backends", lambda: [0])
        assert camera_capture.probe_camera(0)[4] >= camera_capture.DARK_IMAGE_LEVEL

    def test_covered_lens_is_still_dark(self, monkeypatch):
        cv2 = pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src import camera_capture

        monkeypatch.setattr(cv2, "VideoCapture", self._driver([3]))
        monkeypatch.setattr(camera_capture, "_backends", lambda: [0])
        monkeypatch.setattr(camera_capture, "DARK_PROBE_S", 0.05)
        assert camera_capture.probe_camera(0)[4] < camera_capture.DARK_IMAGE_LEVEL
