"""Tests for CameraCapture's background frame reader (issue #76), without a camera."""

import numpy as np
import pytest


class TestThreadedCapture:
    """CameraCapture(threaded=True) with a fake driver instead of a camera."""

    class Driver:
        def __init__(self, frames=None, period=0.005):
            import itertools
            self.count = itertools.count()
            self.frames = frames
            self.period = period
            self.released = False

        def isOpened(self):
            return True

        def read(self):
            import time
            time.sleep(self.period)
            i = next(self.count)
            if self.frames is not None and i >= self.frames:
                return False, None
            return True, np.full((4, 4, 3), i % 256, np.uint8)

        def release(self):
            self.released = True

    def _capture(self, driver):
        pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src.camera_capture import CameraCapture

        cam = CameraCapture(0, threaded=True)
        cam._capture = driver
        cam._start_reader()
        return cam

    def test_slow_loop_gets_the_newest_frame_and_counts_skips(self):
        import time
        cam = self._capture(self.Driver(period=0.005))
        ok, first, t1 = cam.read_frame()
        time.sleep(0.06)  # loop busy for ~12 camera frames
        ok2, second, t2 = cam.read_frame()
        assert ok and ok2 and t2 > t1
        assert second[0, 0, 0] - first[0, 0, 0] >= 5  # newest, not the next one
        assert cam.frames_skipped >= 4
        assert cam.frame_count == 2
        cam.stop()
        assert cam._thread is None

    def test_each_frame_is_returned_once(self):
        cam = self._capture(self.Driver(period=0.002))
        values = [cam.read_frame()[1][0, 0, 0] for _ in range(20)]
        assert all(b > a for a, b in zip(values, values[1:]))
        cam.stop()

    def test_dead_camera_ends_the_stream(self):
        driver = self.Driver(frames=3, period=0.001)
        cam = self._capture(driver)
        results = [cam.read_frame()[0] for _ in range(5)]
        assert results[-1] is False
        cam.stop()
        assert driver.released
