"""
Camera Capture Module — Real-Time Video Ingestion

Manages monocular RGB video capture via OpenCV VideoCapture in the sagittal
plane, from a live camera or a recorded video file, with monotonic
timestamps.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import sys
import time
from typing import Optional, Tuple, Union

import cv2
import numpy as np


class CameraCapture:
    """
    Video frame ingestion and monotonic timestamp management.

    ``source`` may be a camera index (live capture) or a path to a video file
    (offline analysis). For live capture the timestamp is ``time.perf_counter()``
    taken right after the frame is read; for files it is the frame's position
    in the video (CAP_PROP_POS_MSEC), so offline results do not depend on how
    fast the computer processes the frames.
    """

    def __init__(
        self,
        camera_id: Union[int, str] = 0,
        width: int = 1280,
        height: int = 720,
        fps: int = 30,
        use_mjpg: bool = True,
    ) -> None:
        self.camera_id = camera_id
        self.width = width
        self.height = height
        self.fps = fps
        self.use_mjpg = use_mjpg
        self.is_file = isinstance(camera_id, str)
        self._capture: Optional[cv2.VideoCapture] = None
        self._start_time: float = 0.0
        self._frame_count: int = 0

    def start(self) -> bool:
        """
        Opens the stream. For a live camera, requests resolution and frame
        rate, MJPG compression (many USB webcams only reach their full
        resolution at 30 FPS in MJPG mode) and a 1-frame buffer (lowest latency). The values the
        driver actually accepted are read back into width/height/fps.

        Returns:
            True if the stream is open.
        """
        self._capture = None
        if self.is_file:
            cap = cv2.VideoCapture(self.camera_id)
            if not cap.isOpened():
                return False
            self._capture = cap
        else:
            # Default backend first (the one the camera index numbering in the
            # docs refers to); on Windows try DirectShow only if the default
            # backend cannot deliver a frame. Each candidate must return a
            # real frame, not just report "opened".
            backends = [cv2.CAP_ANY]
            if sys.platform.startswith("win"):
                backends.append(cv2.CAP_DSHOW)
            for backend in backends:
                cap = cv2.VideoCapture(self.camera_id, backend)
                if cap.isOpened():
                    self._configure(cap)
                    if self._delivers_frames(cap):
                        self._capture = cap
                        break
                cap.release()
            if self._capture is None:
                return False

        actual_w = int(self._capture.get(cv2.CAP_PROP_FRAME_WIDTH))
        actual_h = int(self._capture.get(cv2.CAP_PROP_FRAME_HEIGHT))
        actual_fps = self._capture.get(cv2.CAP_PROP_FPS)
        if actual_w > 0 and actual_h > 0:
            self.width, self.height = actual_w, actual_h
        if actual_fps and actual_fps > 0:
            self.fps = actual_fps

        self._start_time = time.perf_counter()
        self._frame_count = 0
        return True

    def _configure(self, cap: "cv2.VideoCapture") -> None:
        if self.use_mjpg:
            cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*"MJPG"))
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, self.width)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, self.height)
        cap.set(cv2.CAP_PROP_FPS, self.fps)
        cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)

    @staticmethod
    def _delivers_frames(cap: "cv2.VideoCapture", tries: int = 20) -> bool:
        """Some drivers report 'opened' but never return a frame."""
        for _ in range(tries):
            ok, frame = cap.read()
            if ok and frame is not None and frame.size > 0:
                return True
            time.sleep(0.05)
        return False

    def read_frame(self) -> Tuple[bool, Optional[np.ndarray], float]:
        """
        Reads a single frame.

        Returns:
            Tuple of (success, BGR frame array or None, timestamp_seconds).
        """
        if self._capture is None or not self._capture.isOpened():
            return False, None, 0.0

        success, frame = self._capture.read()
        if self.is_file:
            timestamp = self._capture.get(cv2.CAP_PROP_POS_MSEC) / 1000.0
        else:
            timestamp = time.perf_counter()
        if success:
            self._frame_count += 1
        return success, frame, timestamp

    @property
    def frame_count(self) -> int:
        """Number of frames successfully read since start()."""
        return self._frame_count

    def stop(self) -> None:
        """Releases capture resources."""
        if self._capture is not None:
            self._capture.release()
            self._capture = None

    def get_timestamp(self) -> float:
        """Returns current monotonic timestamp in seconds."""
        return time.perf_counter()
