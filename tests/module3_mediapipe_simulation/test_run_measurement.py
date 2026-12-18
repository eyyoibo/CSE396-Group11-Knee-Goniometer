"""
Tests for the Module 3 measurement additions (issue #74): per-frame timing and
visibility columns in the live_pipeline CSV, the run info file and the
background video recorder. No camera and no pose model are needed.
"""

import csv
import io
import math
from types import SimpleNamespace

import numpy as np
import pytest

from module3_mediapipe_simulation.src import live_pipeline as lp
from module3_mediapipe_simulation.src.angle_calculator import AngleCalculator
from module3_mediapipe_simulation.src.pose_detector import PoseDetector


def _landmarks(vis=(0.95, 0.9, 0.85)):
    lms = [SimpleNamespace(x=0.5, y=0.5, visibility=0.2) for _ in range(33)]
    lms[23] = SimpleNamespace(x=0.5, y=0.2, visibility=vis[0])  # left hip
    lms[25] = SimpleNamespace(x=0.5, y=0.5, visibility=vis[1])  # left knee
    lms[27] = SimpleNamespace(x=0.6, y=0.8, visibility=vis[2])  # left ankle
    lms[31] = SimpleNamespace(x=0.7, y=0.8, visibility=vis[2])  # left foot index
    return lms


def test_analysis_keeps_each_landmark_visibility():
    r = lp.analyze_landmarks(_landmarks(), PoseDetector(), AngleCalculator(), 1280, 720,
                             side="left")
    assert r.landmark_visibility == pytest.approx({"hip": 0.95, "knee": 0.9, "ankle": 0.85})
    assert r.visibility == pytest.approx(0.85)


def test_csv_row_matches_columns_with_and_without_timing():
    r = lp.analyze_landmarks(_landmarks(), PoseDetector(), AngleCalculator(), 1280, 720,
                             side="left")
    timing = lp.FrameTiming(capture_ms=4.25, inference_ms=31.5, display_ms=6.0, fps=29.7,
                            sharpness=512.345, brightness=131.0)
    row = dict(zip(lp.CSV_COLUMNS, lp._csv_row(1.0, 3, r, r.angle_deg, r.angle_deg,
                                               timing=timing)))
    assert len(lp._csv_row(1.0, 3, r, 1.0, 1.0, timing=timing)) == len(lp.CSV_COLUMNS)
    assert row["capture_ms"] == "4.25" and row["inference_ms"] == "31.50"
    assert row["display_ms"] == "6.00" and row["fps"] == "29.70"
    assert (row["hip_visibility"], row["knee_visibility"], row["ankle_visibility"]) == \
        ("0.950", "0.900", "0.850")
    assert row["sharpness"] == "512.35" and row["brightness"] == "131.00"

    empty = dict(zip(lp.CSV_COLUMNS, lp._csv_row(1.0, 4, None, math.nan, math.nan)))
    assert len(empty) == len(lp.CSV_COLUMNS)
    assert empty["inference_ms"] == "" and empty["hip_visibility"] == "" and empty["valid"] == 0


class _FakeCamera:
    """Delivers ``n`` black frames at 30 FPS timestamps."""

    fps = 30.0
    width, height = 64, 48
    backend_name = "FAKE"

    def __init__(self, n):
        self._n, self._i = n, 0

    def read_frame(self):
        if self._i >= self._n:
            return False, None, 0.0
        self._i += 1
        return True, np.zeros((self.height, self.width, 3), np.uint8), self._i / 30.0


class _FakeDetector(PoseDetector):
    def detect_landmarks(self, frame_bgr, timestamp_ms):
        return _landmarks()


def _args(**overrides):
    args = lp.build_arg_parser().parse_args(["--no-display"])
    for key, value in overrides.items():
        setattr(args, key, value)
    return args


def test_process_frames_writes_timing_for_every_frame(capsys):
    buf = io.StringIO()
    writer = csv.writer(buf)
    writer.writerow(lp.CSV_COLUMNS)
    recorded = []
    recorder = SimpleNamespace(write=lambda frame: recorded.append(frame))

    count, duration = lp._process_frames(_args(side="left"), _FakeCamera(10), _FakeDetector(),
                                         writer, None, recorder)
    assert count == 10 and duration == pytest.approx(9 / 30.0)
    assert len(recorded) == 10

    rows = list(csv.DictReader(io.StringIO(buf.getvalue())))
    assert len(rows) == 10
    for row in rows:
        assert float(row["capture_ms"]) >= 0 and float(row["inference_ms"]) >= 0
        assert row["knee_visibility"] == "0.900" and row["valid"] == "1"
        assert float(row["sharpness"]) == 0 and float(row["brightness"]) == 0  # black frames
    assert float(rows[-1]["fps"]) > 0  # wall-clock processing rate


def test_run_metadata(tmp_path):
    args = _args(note="lab, ceiling light, 3 m", record="run.mp4")
    meta = lp.build_run_metadata(args, _FakeCamera(0), PoseDetector().model_path,
                                 frame_count=900, duration_s=29.97,
                                 started_at="2026-12-15T10:00:00+03:00")
    assert meta["note"] == "lab, ceiling light, 3 m"
    assert meta["source"] == {"kind": "camera", "camera_index": 0, "video_path": None,
                              "timestamps": None, "backend": "FAKE",
                              "backend_requested": "auto"}
    assert meta["camera_controls"] == {}  # the fake camera has no controls
    assert meta["requested"] == {"width": 640, "height": 480, "fps": 30}
    assert meta["actual"] == {"width": 64, "height": 48, "driver_fps": 30.0}
    assert meta["model"] == "pose_landmarker_full.task"
    assert meta["settings"]["record"] == "run.mp4" and meta["settings"]["display"] is False
    assert meta["result"] == {"frames": 900, "duration_s": 29.97, "frames_skipped": 0}
    assert lp.metadata_path(str(tmp_path / "still_01.csv")) == tmp_path / "still_01.meta.json"


def test_frame_quality_sees_blur_and_brightness():
    cv2 = pytest.importorskip("cv2")
    from module3_mediapipe_simulation.src.camera_capture import frame_quality

    rng = np.random.default_rng(0)
    sharp = (rng.random((480, 640, 3)) > 0.5).astype(np.uint8) * 255
    blurred = cv2.GaussianBlur(sharp, (15, 15), 5)
    s_sharp, b_sharp = frame_quality(sharp)
    s_blur, _ = frame_quality(blurred)
    assert s_blur < 0.1 * s_sharp
    assert b_sharp == pytest.approx(127.5, abs=2)
    # A 1280 wide frame is halved first, so it costs the same as 640.
    big = cv2.resize(sharp, (1280, 960), interpolation=cv2.INTER_NEAREST)
    assert frame_quality(big)[1] == pytest.approx(b_sharp, abs=2)


class TestRecordedTimestamps:
    def test_replays_the_csv_times_and_rate(self):
        times = [0.0, 0.05, 0.095, 0.14]
        cam = lp.RecordedTimestamps(_FakeCamera(4), times)
        assert cam.fps == pytest.approx(3 / 0.14)
        assert cam.width == 64 and cam.backend_name == "FAKE"  # passed through
        got = [cam.read_frame()[2] for _ in range(4)]
        assert got == times
        assert cam.read_frame()[0] is False
        assert cam.frames_matched

    def test_more_video_frames_than_rows(self):
        cam = lp.RecordedTimestamps(_FakeCamera(5), [0.0, 0.1, 0.2])
        while cam.read_frame()[0]:
            pass
        assert cam.extra_frames == 1 and not cam.frames_matched

    def test_video_shorter_than_csv(self):
        cam = lp.RecordedTimestamps(_FakeCamera(2), [0.0, 0.1, 0.2])
        while cam.read_frame()[0]:
            pass
        assert not cam.frames_matched

    def test_stopping_early_is_not_a_mismatch(self):
        cam = lp.RecordedTimestamps(_FakeCamera(5), [0.0, 0.1, 0.2, 0.3, 0.4])
        cam.read_frame()
        assert cam.frames_matched

    def test_needs_two_rows(self):
        with pytest.raises(ValueError):
            lp.RecordedTimestamps(_FakeCamera(1), [0.0])

    def test_load_csv_timestamps_and_cli_check(self, tmp_path, capsys):
        path = tmp_path / "run.csv"
        path.write_text("timestamp_s,frame\n0.0000,0\n0.0470,1\n")
        assert lp.load_csv_timestamps(str(path)) == [0.0, 0.047]
        assert lp.main(["--timestamps", str(path), "--no-display"]) == 2
        assert "--timestamps needs --video" in capsys.readouterr().err


class TestVideoRecorder:
    def test_writes_every_frame_without_the_later_overlay(self, tmp_path):
        cv2 = pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src.video_recorder import VideoRecorder

        path = tmp_path / "clip.avi"
        rec = VideoRecorder(str(path), 64, 48, 30.0, queue_size=2)
        rec.start()
        for i in range(12):
            frame = np.full((48, 64, 3), 10 * i, np.uint8)
            rec.write(frame)
            frame[:] = 255  # drawing on the caller's frame must not reach the file
        rec.stop()
        rec.stop()  # second call is harmless
        assert rec.frames_written == 12

        cap = cv2.VideoCapture(str(path))
        frames = []
        while True:
            ok, f = cap.read()
            if not ok:
                break
            frames.append(f)
        cap.release()
        assert len(frames) == 12
        assert frames[3].mean() == pytest.approx(30, abs=6)

    def test_wrong_frame_size_is_reported(self, tmp_path):
        pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src.video_recorder import VideoRecorder

        rec = VideoRecorder(str(tmp_path / "clip.avi"), 64, 48, 30.0)
        rec.start()
        rec.write(np.zeros((10, 10, 3), np.uint8))
        with pytest.raises(OSError, match="does not match"):
            rec.stop()

    def test_unsupported_suffix(self, tmp_path):
        pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src.video_recorder import VideoRecorder

        with pytest.raises(ValueError):
            VideoRecorder(str(tmp_path / "clip.gif"), 64, 48, 30.0).start()


class _InterruptedCamera(_FakeCamera):
    """Ctrl+C arrives while waiting for frame ``n + 1``."""

    def read_frame(self):
        if self._i >= self._n:
            raise KeyboardInterrupt
        return super().read_frame()


def test_ctrl_c_stops_like_q(capsys):
    buf = io.StringIO()
    writer = csv.writer(buf)
    count, duration = lp._process_frames(_args(side="left"), _InterruptedCamera(3),
                                         _FakeDetector(), writer, None)
    assert count == 3 and duration == pytest.approx(2 / 30.0)
    assert len(buf.getvalue().strip().splitlines()) == 3  # rows written so far are kept
    assert "Stopped with Ctrl+C" in capsys.readouterr().out


class _NobodyDetector(PoseDetector):
    def detect_landmarks(self, frame_bgr, timestamp_ms):
        return None


def test_no_person_hint(capsys):
    shown = []
    display = SimpleNamespace(show=lambda *a, hint="", **k: shown.append(hint) or True)
    lp._process_frames(_args(), _FakeCamera(150), _NobodyDetector(), None, display)
    assert shown[0] == "" and shown[-1] == lp.NO_PERSON_HINT  # after 3 s
    assert shown.index(lp.NO_PERSON_HINT) == 90  # frame 90 is at 3.0 s (30 FPS)
    assert capsys.readouterr().out.count("no person found") == 1  # once per 10 s
