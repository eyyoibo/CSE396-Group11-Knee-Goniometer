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


class TestRotation:
    """CameraCapture(rotate=...) for cameras that deliver the image upside down."""

    class Driver:
        def isOpened(self):
            return True

        def read(self):
            frame = np.zeros((4, 6, 3), np.uint8)
            frame[0, 0] = 255  # marks the top-left corner
            return True, frame

        def get(self, prop):
            return 0.0

        def release(self):
            pass

    def _capture(self, rotate, threaded=False):
        pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src.camera_capture import CameraCapture

        cam = CameraCapture(0, rotate=rotate, threaded=threaded)
        cam._capture = self.Driver()
        if threaded:
            cam._start_reader()
        return cam

    @pytest.mark.parametrize("threaded", [False, True])
    def test_upside_down_camera_is_turned(self, threaded):
        cam = self._capture(180, threaded)
        ok, frame, _ = cam.read_frame()
        cam.stop()
        assert ok and frame.shape == (4, 6, 3)
        assert frame[3, 5, 0] == 255 and frame[0, 0, 0] == 0

    def test_sideways_rotation_swaps_the_size(self):
        cam = self._capture(90)
        ok, frame, _ = cam.read_frame()
        assert frame.shape == (6, 4, 3)
        assert frame[0, 3, 0] == 255  # top-left went to top-right

    def test_bad_rotation(self):
        pytest.importorskip("cv2")
        from module3_mediapipe_simulation.src.camera_capture import CameraCapture

        with pytest.raises(ValueError):
            CameraCapture(0, rotate=45)
