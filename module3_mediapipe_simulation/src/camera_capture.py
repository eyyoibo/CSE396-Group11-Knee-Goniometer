"""
Camera Capture Module — Real-Time Video Ingestion

Manages monocular RGB video capture via OpenCV VideoCapture in the sagittal
plane, from a live camera or a recorded video file, with monotonic
timestamps.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import sys
import threading
import time
from typing import Any, Dict, List, Optional, Tuple, Union

import cv2
import numpy as np

from .camera_controls import ControlReport, ControlSettings, apply_controls, restore_auto

# Camera indices probed by list_cameras(). OpenCV has no portable way to
# enumerate devices, so the indices are simply tried in turn.
MAX_CAMERA_INDEX = 5


# Clockwise rotation in degrees -> cv2.rotate code. Some cameras deliver the
# image upside down: the team laptop's camera 0 does through DirectShow
# (Media Foundation, which would apply the driver's rotation, hangs on it),
# and MediaPipe does not find an upside-down person.
ROTATIONS = {
    0: None,
    90: cv2.ROTATE_90_CLOCKWISE,
    180: cv2.ROTATE_180,
    270: cv2.ROTATE_90_COUNTERCLOCKWISE,
}

# How long one backend may take to open a camera before the next one is tried.
OPEN_TIMEOUT_S = 5.0
# Mean grey level below which a probed camera is reported as dark (lens
# covered or facing a surface): a working camera in a lit room gives 100+.
DARK_IMAGE_LEVEL = 15.0
# Webcams deliver black frames for a moment after opening while their
# auto-exposure starts; the probe watches this long before calling one dark.
DARK_PROBE_S = 1.0


def _backends() -> List[int]:
    """
    Capture backends to try, in order.

    On Windows: Media Foundation first, which runs the A4Tech side camera at
    25 - 30 FPS where DirectShow reaches 15, then DirectShow. Media Foundation
    hangs while opening some cameras (the laptop camera and the Logitech C270
    on the team laptop, at any resolution); _open_capture() gives up on it
    after OPEN_TIMEOUT_S and DirectShow opens them. Elsewhere: the platform
    default.
    """
    if sys.platform == "win32":
        return [cv2.CAP_MSMF, cv2.CAP_DSHOW]
    return [cv2.CAP_ANY]


def _open_capture(index: Union[int, str], api: int,
                  timeout_s: float = OPEN_TIMEOUT_S) -> Optional["cv2.VideoCapture"]:
    """
    Opens ``cv2.VideoCapture(index, api)``, giving up after ``timeout_s``.

    The constructor runs in a daemon thread, because a hanging driver cannot
    be interrupted. Measured on the team laptop: while a Media Foundation
    open hangs, DirectShow still opens the same camera, and the program exits
    normally. A capture that opens after the timeout is released at once, so
    it does not keep the camera.

    Returns:
        The capture (possibly not opened), or None if the open timed out.
    """
    box: Dict[str, Any] = {"abandoned": False}
    lock = threading.Lock()

    def target() -> None:
        cap = cv2.VideoCapture(index, api)
        with lock:
            if box["abandoned"]:
                cap.release()
            else:
                box["cap"] = cap

    thread = threading.Thread(target=target, name="CameraOpen", daemon=True)
    thread.start()
    thread.join(timeout_s)
    with lock:
        if "cap" not in box:
            box["abandoned"] = True
            return None
        return box["cap"]


# --backend names -> OpenCV capture API. "auto" is the platform default above.
BACKENDS = {"auto": None, "msmf": cv2.CAP_MSMF, "dshow": cv2.CAP_DSHOW}


def probe_camera(index: int, tries: int = 6) -> Optional[Tuple[int, int, float, str, float]]:
    """
    Checks whether a camera index really works, without keeping it open.

    A camera is only reported as usable when it delivers an actual frame:
    on Windows, ``isOpened()`` is true for indices that never return one
    (virtual devices, a camera already claimed by another application).

    Args:
        index: Camera index to try.
        tries: How many frame reads to attempt before giving up.

    Returns:
        ``(width, height, fps, backend, brightness)``: what the driver reports,
        the backend that opened it (e.g. "MSMF", "DSHOW") and the mean grey
        level of the last frame read; None if the index is unusable.
    """
    for backend in _backends():
        cap = _open_capture(index, backend)
        if cap is None:
            continue
        try:
            if not cap.isOpened():
                continue
            frame = None
            for _ in range(tries):
                ok, img = cap.read()
                if ok and img is not None and img.size > 0:
                    frame = img
                    break
                time.sleep(0.03)
            if frame is not None:
                # Brightest frame of the first second: the first frames of a
                # webcam are black until its auto-exposure has started.
                brightness = float(frame.mean())
                deadline = time.perf_counter() + DARK_PROBE_S
                while brightness < DARK_IMAGE_LEVEL and time.perf_counter() < deadline:
                    ok, img = cap.read()
                    if ok and img is not None and img.size > 0:
                        brightness = max(brightness, float(img.mean()))
                height, width = frame.shape[:2]
                fps = cap.get(cv2.CAP_PROP_FPS) or 0.0
                try:
                    name = cap.getBackendName()
                except cv2.error:
                    name = ""
                return int(width), int(height), float(fps), name, brightness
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
        ``[(index, label)]`` such as
        ``[(0, "Camera 0 - 640x480 @ 30 FPS (MSMF)")]``, in index order. A
        camera whose image is almost black gets "dark image: lens covered?".
        Indices change when cameras are plugged in or out. Empty if no camera responded: every index was absent
        or already in use by another application.
    """
    found: List[Tuple[int, str]] = []
    for index in range(max_index + 1):
        info = probe_camera(index)
        if info is None:
            continue
        width, height, fps, backend, brightness = info
        label = f"Camera {index} - {width}x{height}"
        if fps > 0:
            label += f" @ {fps:.0f} FPS"
        if backend:
            label += f" ({backend})"
        if brightness < DARK_IMAGE_LEVEL:
            label += " - dark image: lens covered?"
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
    # 16-bit Laplacian + meanStdDev: same value as a float64 Laplacian's
    # var(), about 1 ms instead of 4.4 ms at 640x480 (issue #76).
    _, std = cv2.meanStdDev(cv2.Laplacian(grey, cv2.CV_16S))
    return float(std[0, 0]) ** 2, float(cv2.mean(grey)[0])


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
        threaded: bool = False,
        rotate: int = 0,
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
            threaded: For a live camera, read frames in a background thread
                that keeps only the newest one, so processing always gets
                the latest frame and never waits for the driver while one
                is ready. Frames the loop was too slow for are counted in
                ``frames_skipped``. Ignored for video files, where no frame
                may be skipped.
            rotate: Clockwise rotation (0, 90, 180 or 270 degrees) applied to
                every frame, for a camera that delivers its image upside down
                or sideways. ``width`` and ``height`` describe the rotated
                frame.
        """
        if backend not in BACKENDS:
            raise ValueError(f"backend must be one of {', '.join(BACKENDS)}")
        if rotate not in ROTATIONS:
            raise ValueError("rotate must be 0, 90, 180 or 270")
        self.rotate = rotate
        self.backend = backend
        self.controls = controls
        self.threaded = threaded
        self.frames_skipped = 0  # camera frames replaced before read_frame() took them
        self._thread: Optional[threading.Thread] = None
        self._cond = threading.Condition()
        self._latest: Optional[Tuple[np.ndarray, float]] = None
        self._latest_seq = 0  # frames delivered by the reader thread
        self._taken_seq = 0  # last frame handed out by read_frame()
        self._reader_stop = False
        self._reader_failed = False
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
                cap = _open_capture(self.camera_id, backend)
                if cap is None:  # driver hung while opening: try the next backend
                    continue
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
            if self.rotate in (90, 270):
                self.width, self.height = actual_h, actual_w
        if actual_fps and actual_fps > 0:
            self.fps = actual_fps
        try:
            self.backend_name = self._capture.getBackendName()
        except cv2.error:
            self.backend_name = ""
        if self.controls is not None and not self.is_file:
            self.control_report = apply_controls(self._capture, self.controls)
        if self.threaded and not self.is_file:
            self._start_reader()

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
        Reads a single frame, rotated by ``rotate``.

        Returns:
            Tuple of (success, BGR frame array or None, timestamp_seconds).
        """
        success, frame, timestamp = self._read_raw()
        code = ROTATIONS[self.rotate]
        if success and frame is not None and code is not None:
            frame = cv2.rotate(frame, code)
        return success, frame, timestamp

    def _read_raw(self) -> Tuple[bool, Optional[np.ndarray], float]:
        if self._capture is None or not self._capture.isOpened():
            return False, None, 0.0
        if self._thread is not None:
            return self._read_latest()

        success, frame = self._capture.read()
        if self.is_file:
            timestamp = self._capture.get(cv2.CAP_PROP_POS_MSEC) / 1000.0
        else:
            timestamp = time.perf_counter()
        if success:
            self._frame_count += 1
        return success, frame, timestamp

    def _start_reader(self) -> None:
        """Starts the background reader on the open capture (threaded mode)."""
        self._reader_stop = self._reader_failed = False
        self._latest, self._latest_seq, self._taken_seq = None, 0, 0
        self.frames_skipped = 0
        self._thread = threading.Thread(target=self._reader, name="CameraReader", daemon=True)
        self._thread.start()

    def _reader(self, max_failures: int = 50) -> None:
        """Background thread: keeps the newest frame and its capture time."""
        failures = 0
        while not self._reader_stop:
            ok, frame = self._capture.read()
            ts = time.perf_counter()
            with self._cond:
                if ok and frame is not None:
                    failures = 0
                    self._latest = (frame, ts)
                    self._latest_seq += 1
                else:
                    failures += 1
                    if failures >= max_failures:  # camera unplugged or claimed
                        self._reader_failed = True
                self._cond.notify_all()
                if self._reader_failed:
                    return

    def _read_latest(self, timeout_s: float = 2.0) -> Tuple[bool, Optional[np.ndarray], float]:
        """Waits for a frame newer than the last one returned."""
        with self._cond:
            if not self._cond.wait_for(
                    lambda: self._latest_seq > self._taken_seq or self._reader_failed,
                    timeout=timeout_s) or self._latest_seq <= self._taken_seq:
                return False, None, 0.0
            self.frames_skipped += self._latest_seq - self._taken_seq - 1
            self._taken_seq = self._latest_seq
            frame, ts = self._latest  # type: ignore[misc]
        self._frame_count += 1
        return True, frame, ts

    @property
    def failed(self) -> bool:
        """True once the background reader gave up on the camera (unplugged or claimed)."""
        return self._reader_failed

    @property
    def frame_count(self) -> int:
        """Number of frames successfully read since start()."""
        return self._frame_count

    def stop(self) -> None:
        """Releases capture resources."""
        if self._thread is not None:
            self._reader_stop = True
            self._thread.join(timeout=2.0)
            self._thread = None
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
