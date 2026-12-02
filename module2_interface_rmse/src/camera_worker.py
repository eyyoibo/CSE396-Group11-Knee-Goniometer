"""
Camera Worker — Module 3 Pose Stream in a Background Thread

Runs Module 3's PoseStream (camera + MediaPipe + knee/ankle angles) in a
QThread and forwards every frame's angles and a small annotated preview image
to the UI thread. All OpenCV / MediaPipe code stays inside Module 3.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

from typing import Optional

from PyQt6.QtCore import QThread, pyqtSignal
from PyQt6.QtGui import QImage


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
                 model_path: Optional[str] = None, parent=None) -> None:
        super().__init__(parent)
        self.camera_index = camera_index
        self._side = side
        self.model_path = model_path
        self._stream = None
        self._running = False

    def set_side(self, side: str) -> None:
        """'auto', 'left' or 'right'; takes effect from the next frame."""
        self._side = side
        if self._stream is not None:
            self._stream.side = side

    def stop(self) -> None:
        self._running = False
        self.wait(3000)

    def run(self) -> None:
        try:
            from module3_mediapipe_simulation.src.pose_stream import PoseStream
        except ImportError as exc:
            self.failed.emit(f"Camera packages missing ({exc}). Install "
                             "module3_mediapipe_simulation/requirements.txt.")
            return

        stream = PoseStream(source=self.camera_index, side=self._side, model_path=self.model_path)
        try:
            info = stream.open()
        except Exception as exc:  # model missing, camera busy, MediaPipe error
            stream.close()
            self.failed.emit(str(exc))
            return

        self._stream = stream
        self.started_ok.emit(info)
        self._running = True
        try:
            while self._running:
                out = stream.read()
                if out is None:
                    continue
                sample, rgb = out
                self.sample.emit(sample)
                img = QImage(rgb.data, rgb.shape[1], rgb.shape[0], rgb.strides[0],
                             QImage.Format.Format_RGB888).copy()
                self.preview.emit(img)
        except Exception as exc:
            self.failed.emit(f"Camera stopped: {exc}")
        finally:
            self._stream = None
            stream.close()
