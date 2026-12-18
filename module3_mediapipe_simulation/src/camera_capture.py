"""
Camera Capture Module — Real-Time Video Ingestion

Manages monocular RGB video capture via OpenCV VideoCapture in the sagittal
plane, from a live camera or a recorded video file, with monotonic
timestamps.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import time
from typing import Any, Dict, List, Optional, Tuple, Union

import cv2
import numpy as np

from .camera_controls import ControlReport, ControlSettings, apply_controls, restore_auto

# Camera indices probed by list_cameras(). OpenCV has no portable way to
# enumerate devices, so the indices are simply tried in turn.
MAX_CAMERA_INDEX = 5


def _backends() -> List[int]:
    """
    Capture backends to try, in order: only the platform default.

    On Windows that is Media Foundation, which opens a laptop webcam at about 30 FPS where
    DirectShow only reached about 10. Known limitation: Media Foundation can hang while
    opening some USB webcams (seen with a Logitech one), and a hang cannot be recovered from.
    Putting ``cv2.CAP_DSHOW`` in front of the list opens those webcams (at about 7-14 FPS).
    """
    return [cv2.CAP_ANY]


# --backend names -> OpenCV capture API. "auto" is the platform default above.
BACKENDS = {"auto": None, "msmf": cv2.CAP_MSMF, "dshow": cv2.CAP_DSHOW}


def probe_camera(index: int, tries: int = 6) -> Optional[Tuple[int, int, float]]:
    """
    Checks whether a camera index really works, without keeping it open.

    A camera is only reported as usable when it delivers an actual frame:
    on Windows, ``isOpened()`` is true for indices that never return one
    (virtual devices, a camera already claimed by another application).

    Args:
        index: Camera index to try.
        tries: How many frame reads to attempt before giving up.

    Returns:
        ``(width, height, fps)`` the driver reports, or None if the index is
        unusable.
    """
    for backend in _backends():
        cap = cv2.VideoCapture(index, backend)
        try:
            if not cap.isOpened():
                continue
            for _ in range(tries):
                ok, frame = cap.read()
                if ok and frame is not None and frame.size > 0:
                    height, width = frame.shape[:2]
                    fps = cap.get(cv2.CAP_PROP_FPS) or 0.0
                    return int(width), int(height), float(fps)
                time.sleep(0.03)
        finally:
            cap.release()
    return None


def list_cameras(max_index: int = MAX_CAMERA_INDEX) -> List[Tuple[int, str]]:
    """
    Finds the camera indices that are actually usable right now.

    Probing opens each device in turn, so it takes a second or two and must
    not run on a GUI thread; Module 2 calls it from a worker thread
    (``camera_worker.CameraScanner``).

    Args:
        max_index: Highest index to try (0..max_index inclusive).

    Returns:
        ``[(index, label)]`` such as ``[(0, "Camera 0 - 640x480 @ 30 FPS")]``,
        in index order. Empty if no camera responded: every index was absent
        or already in use by another application.
    """
    found: List[Tuple[int, str]] = []
    for index in range(max_index + 1):
        info = probe_camera(index)
        if info is None:
            continue
        width, height, fps = info
        label = f"Camera {index} - {width}x{height}"
        if fps > 0:
            label += f" @ {fps:.0f} FPS"
        found.append((index, label))
    return found


# Frames wider than this are halved before frame_quality() measures them.
QUALITY_MAX_WIDTH = 640


def frame_quality(frame_bgr: np.ndarray) -> Tuple[float, float]:
    """
    Image sharpness and brightness of one frame, to see focus hunting and
    auto-exposure changes over a run.

    Sharpness is the variance of the Laplacian of the grey image,
    ``var(d2I/dx2 + d2I/dy2)``: high when edges are crisp, falling when the
    image blurs. It depends on the scene, so compare it only within a run or
    between runs of the same scene. Brightness is the mean grey level
    (0..255). Frames wider than QUALITY_MAX_WIDTH are halved first (about
    1 ms at 640x480), which keeps the two numbers comparable between 640 and
    1280 wide cameras only roughly; compare runs at the same resolution.

    Args:
        frame_bgr: OpenCV BGR image (H x W x 3, uint8).

    Returns:
        (sharpness, brightness).
    """
    grey = cv2.cvtColor(frame_bgr, cv2.COLOR_BGR2GRAY)
    while grey.shape[1] > QUALITY_MAX_WIDTH:
        grey = cv2.pyrDown(grey)
    sharpness = float(cv2.Laplacian(grey, cv2.CV_64F).var())
    return sharpness, float(grey.mean())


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
        backend: str = "auto",
        controls: Optional[ControlSettings] = None,
    ) -> None:
        """
        Args:
            camera_id: Camera index, or a video file path.
            width, height, fps: Requested capture mode (the driver may refuse).
            use_mjpg: Ask for MJPG compression (needed for 720p30 on many webcams).
            backend: "auto" (platform default), "msmf" or "dshow" (Windows).
                Drivers accept manual exposure on one backend and not the
                other, and Media Foundation can hang on some USB webcams.
            controls: Exposure / white balance / focus handling after the
                camera opens (see camera_controls); None leaves the driver's
                automatic controls alone. Ignored for video files.
        """
        if backend not in BACKENDS:
            raise ValueError(f"backend must be one of {', '.join(BACKENDS)}")
        self.backend = backend
        self.controls = controls
        # Outcome of the controls, set by start(); see ControlReport.
        self.control_report: Optional[ControlReport] = None
        self.camera_id = camera_id
        self.width = width
        self.height = height
        self.fps = fps
        self.use_mjpg = use_mjpg
        self.is_file = isinstance(camera_id, str)
        self._capture: Optional[cv2.VideoCapture] = None
        self._start_time: float = 0.0
        self._frame_count: int = 0
        # Capture backend OpenCV actually used (e.g. "MSMF", "DSHOW", "FFMPEG"),
        # set by start(); recorded with each measurement run.
        self.backend_name: str = ""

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
            # See _backends() for the order. Each candidate must return a real
            # frame, not just report "opened".
            chosen = BACKENDS[self.backend]
            for backend in ([chosen] if chosen is not None else _backends()):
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
        try:
            self.backend_name = self._capture.getBackendName()
        except cv2.error:
            self.backend_name = ""
        if self.controls is not None and not self.is_file:
            self.control_report = apply_controls(self._capture, self.controls)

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
            # Drivers keep manual exposure etc. for the next application.
            restore_auto(self._capture, self.control_report)
            self._capture.release()
            self._capture = None

    def control_summary(self) -> Dict[str, Any]:
        """Control results for the run info: {} if controls were not applied."""
        return self.control_report.as_dict() if self.control_report else {}

    def get_timestamp(self) -> float:
        """Returns current monotonic timestamp in seconds."""
        return time.perf_counter()
