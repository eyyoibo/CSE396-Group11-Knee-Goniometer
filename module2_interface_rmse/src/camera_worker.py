"""
Camera Worker — Module 3 Pose Stream in a Background Thread

Runs Module 3's PoseStream (camera + MediaPipe + knee/ankle angles) in a
QThread and forwards every frame's angles and a small annotated preview image
to the UI thread. All OpenCV / MediaPipe code stays inside Module 3.

Stopping: ``request_stop()`` sets a thread-safe flag that is checked while
the camera is still opening and before every frame, so a stop request made
during the (slow) camera start-up is not lost.

``CameraScanner`` does the same for device discovery: probing camera indices
takes a second or two per device, far too long for the UI thread.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import threading
from typing import List, Optional, Tuple

from PyQt6.QtCore import QThread, pyqtSignal
from PyQt6.QtGui import QImage


class CameraScanner(QThread):
    """
    Finds the usable camera indices in a background thread.

    Signals:
        found(list): ``[(index, label)]`` for every camera that returned a
            real frame, in index order; empty if none did.
        failed(str): the vision packages are missing, so nothing was probed.
    """

    found = pyqtSignal(list)
    failed = pyqtSignal(str)

    def __init__(self, max_index: int = 5, parent=None) -> None:
        super().__init__(parent)
        self.max_index = max_index

    def run(self) -> None:
        try:
            from module3_mediapipe_simulation.src.camera_capture import list_cameras
        except ImportError as exc:
            self.failed.emit(f"Camera packages missing ({exc}). Install "
                             "module3_mediapipe_simulation/requirements.txt.")
            return
        try:
            cameras: List[Tuple[int, str]] = list_cameras(self.max_index)
        except Exception as exc:  # a broken driver can raise from OpenCV
            self.failed.emit(f"Camera scan failed: {exc}")
            return
        self.found.emit(cameras)


class CameraWorker(QThread):
    """
    Signals:
        started_ok(str): camera opened; text describes resolution / FPS.
        failed(str): camera or model could not be opened, or capture stopped.
        sample(dict): one processed frame (see PoseStream.read()).
        preview(QImage): downscaled annotated frame.
    """

    started_ok = pyqtSignal(str)
    failed = pyqtSignal(str)
    sample = pyqtSignal(dict)
    preview = pyqtSignal(QImage)

    def __init__(self, camera_index: int = 1, side: str = "auto",
                 model_path: Optional[str] = None, cutoff_hz: float = 0.0,
                 median_window: int = 1, backend: str = "auto",
                 lock_controls: bool = True, landmark_smoothing: bool = True,
                 rotate: int = 0, angle_min_cutoff_hz: float = 0.2,
                 angle_beta: float = 0.05, parent=None) -> None:
        """
        Args:
            rotate: clockwise rotation of every frame (0, 90, 180, 270), for
                a camera that delivers its image upside down or sideways.
            cutoff_hz, median_window, landmark_smoothing, angle_min_cutoff_hz,
                angle_beta: display smoothing, see PoseStream.set_smoothing.
            backend: capture backend, "auto", "msmf" or "dshow".
            lock_controls: lock exposure, white balance and focus once they
                have settled (Module 3 camera_controls); False leaves the
                camera's automatic controls on.
        """
        super().__init__(parent)
        self.backend = backend
        self.lock_controls = lock_controls
        self.rotate = rotate
        self.camera_index = camera_index
        self._side = side
        self.model_path = model_path
        self._smoothing = (cutoff_hz, median_window, landmark_smoothing,
                           angle_min_cutoff_hz, angle_beta)
        self._stream = None
        self._stop = threading.Event()
        self._lock = threading.Lock()

    def set_side(self, side: str) -> None:
        """'auto', 'left' or 'right'; takes effect from the next frame."""
        with self._lock:
            self._side = side
            if self._stream is not None:
                self._stream.side = side

    def set_smoothing(self, cutoff_hz: float, median_window: int,
                      landmark_smoothing: bool = True, angle_min_cutoff_hz: float = 0.2,
                      angle_beta: float = 0.05) -> None:
        """Display smoothing; takes effect from the next frame."""
        with self._lock:
            self._smoothing = (cutoff_hz, median_window, landmark_smoothing,
                               angle_min_cutoff_hz, angle_beta)
            if self._stream is not None:
                self._stream.set_smoothing(*self._smoothing)

    def request_stop(self) -> None:
        """Asks the thread to stop; returns immediately."""
        self._stop.set()

    def stop(self, timeout_ms: int = 3000) -> bool:
        """Requests a stop and waits; True if the thread has finished."""
        self._stop.set()
        return self.wait(timeout_ms)

    def run(self) -> None:
        try:
            from module3_mediapipe_simulation.src.pose_stream import PoseStream
        except ImportError as exc:
            self.failed.emit(f"Camera packages missing ({exc}). Install "
                             "module3_mediapipe_simulation/requirements.txt.")
            return

        from module3_mediapipe_simulation.src.camera_controls import ControlSettings

        cutoff, median, landmarks = self._smoothing[:3]
        mode = "lock" if self.lock_controls else "auto"
        stream = PoseStream(source=self.camera_index, side=self._side,
                            model_path=self.model_path, cutoff_hz=cutoff, median_window=median,
                            landmark_smoothing=landmarks, backend=self.backend,
                            rotate=self.rotate,
                            controls=ControlSettings(mode, mode, mode))
        try:
            info = stream.open()
        except Exception as exc:  # model missing, camera busy, MediaPipe error
            stream.close()
            if not self._stop.is_set():
                self.failed.emit(str(exc))
            return
        if self._stop.is_set():  # stopped while the camera was opening
            stream.close()
            return

        with self._lock:
            self._stream = stream
            stream.side = self._side
            stream.set_smoothing(*self._smoothing)
        self.started_ok.emit(info)
        try:
            while not self._stop.is_set():
                with self._lock:
                    out = stream.read()
                if out is None or self._stop.is_set():
                    continue
                sample, rgb = out
                self.sample.emit(sample)
                img = QImage(rgb.data, rgb.shape[1], rgb.shape[0], rgb.strides[0],
                             QImage.Format.Format_RGB888).copy()
                self.preview.emit(img)
        except Exception as exc:
            if not self._stop.is_set():
                self.failed.emit(f"Camera stopped: {exc}")
        finally:
            with self._lock:
                self._stream = None
            stream.close()
