"""Tests for PoseStream.read() when the camera stops delivering frames, without a camera."""

import time

import numpy as np
import pytest

pytest.importorskip("cv2")


class _Driver:
    """Delivers ``frames`` frames, then fails ``misses`` reads (None = for good)."""

    def __init__(self, frames, misses=None):
        self.frames, self.misses, self.count = frames, misses, 0

    def isOpened(self):
        return True

    def read(self):
        time.sleep(0.001)
        self.count += 1
        lost = self.count > self.frames and (
            self.misses is None or self.count <= self.frames + self.misses)
        return (False, None) if lost else (True, np.zeros((48, 64, 3), np.uint8))

    def release(self):
        pass


def _stream(driver):
    """A PoseStream on the fake driver, with a detector that finds nobody."""
    from module3_mediapipe_simulation.src.angle_calculator import AngleCalculator
    from module3_mediapipe_simulation.src.camera_capture import CameraCapture
    from module3_mediapipe_simulation.src.live_pipeline import FpsMeter
    from module3_mediapipe_simulation.src.pose_detector import PoseDetector
    from module3_mediapipe_simulation.src.pose_stream import PoseStream
    from module3_mediapipe_simulation.src.simulation_renderer import SimulationRenderer

    stream = PoseStream(source=0)
    stream._detector = PoseDetector()
    stream._detector.detect_landmarks = lambda frame, t_ms: None
    stream._make_filters()
    stream._calculator, stream._renderer = AngleCalculator(), SimulationRenderer()
    stream._fps = FpsMeter()
    stream._camera = CameraCapture(0, threaded=True)
    stream._camera._capture = driver
    stream._camera._start_reader()
    return stream


def test_unplugged_camera_raises_instead_of_returning_none_forever():
    stream = _stream(_Driver(frames=3))
    with pytest.raises(RuntimeError, match="[Cc]amera 0"):
        for _ in range(20):
            stream.read()
    stream.close()
    assert stream.read() is None  # closed, not failed


def test_short_dropout_is_survived():
    stream = _stream(_Driver(frames=3, misses=20))
    deadline = time.perf_counter() + 5.0
    while stream._camera._latest_seq < 10 and time.perf_counter() < deadline:
        stream.read()
    assert stream.read() is not None
    stream.close()


def test_end_of_a_video_file_is_not_an_error():
    from module3_mediapipe_simulation.src.camera_capture import CameraCapture

    stream = _stream(_Driver(frames=3))
    stream._camera.stop()
    stream._camera = CameraCapture("run.mp4")
    stream._camera._capture = type("File", (_Driver,), {"get": lambda self, prop: 0.0})(0)
    assert stream.read() is None
    stream.close()
