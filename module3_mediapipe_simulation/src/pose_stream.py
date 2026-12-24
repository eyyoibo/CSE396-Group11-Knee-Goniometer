"""
Pose Stream — Frame-by-Frame Pose Angles for Other Applications

Wraps camera capture, MediaPipe pose estimation, knee/ankle angle calculation,
causal display filtering and overlay drawing behind one small interface, so
other modules (e.g. the Module 2 desktop app) can use the camera pipeline
without importing OpenCV or MediaPipe themselves.

    stream = PoseStream(source=1)
    info = stream.open()            # raises on failure
    while running:
        out = stream.read()         # (sample dict, preview RGB array) or None
    stream.close()

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
from typing import Any, Dict, List, Optional, Sequence, Tuple, Union

import numpy as np

from .angle_calculator import AngleCalculator
from .camera_controls import ControlSettings
from .landmark_filter import ANGLE_BETA, ANGLE_MIN_CUTOFF_HZ, LandmarkSmoother
from .live_pipeline import (
    DisplaySmoother,
    FpsMeter,
    RateMeter,
    _draw,
    analyze_landmarks,
    scale_analysis,
)
from .pose_detector import PoseDetector


def landmarks_as_tuples(landmarks: Optional[Sequence[Any]]) -> Optional[List[Tuple[float, ...]]]:
    """
    Plain ``(x, y, z, visibility)`` tuples for the 33 pose landmarks.

    x and y are normalized to the frame width and height; z is the depth relative to
    the hips on roughly the same scale as x (smaller = closer to the camera). A missing
    z or visibility becomes 0.0. Returns None if no person was found.
    """
    if landmarks is None:
        return None
    return [(float(p.x), float(p.y), float(getattr(p, "z", 0.0) or 0.0),
             float(getattr(p, "visibility", 0.0) or 0.0)) for p in landmarks]


class PoseStream:
    """Camera -> MediaPipe -> knee and ankle angles, one frame per read()."""

    def __init__(
        self,
        source: Union[int, str] = 1,
        side: str = "auto",
        model_path: Optional[str] = None,
        width: int = 640,
        height: int = 480,
        fps: int = 30,
        visibility: float = 0.6,
        cutoff_hz: float = 0.0,
        median_window: int = 1,
        preview_width: int = 480,
        backend: str = "auto",
        controls: Optional[ControlSettings] = None,
        landmark_smoothing: bool = True,
        rotate: int = 0,
    ) -> None:
        """
        Args:
            rotate: clockwise rotation of every frame (0, 90, 180, 270), for
                a camera that delivers its image upside down or sideways.
            landmark_smoothing: smooth the landmarks with a One Euro filter
                before the displayed angle is computed (issue #77). The raw
                angles (``knee``, ``ankle``) never are.
            backend: "auto", "msmf" or "dshow" (see CameraCapture).
            controls: exposure / white balance / focus handling; None locks
                all three after they settle (ControlSettings()). Pass
                ``ControlSettings("auto", "auto", "auto")`` to leave the
                camera's automatic controls on.
        """
        self.backend = backend
        self.controls = controls if controls is not None else ControlSettings()
        self.control_report: Any = None
        self.source = source
        self.side = side
        self.model_path = model_path
        self.width, self.height, self.fps = width, height, fps
        self.visibility = visibility
        self.cutoff_hz = cutoff_hz
        self.median_window = median_window
        self.landmark_smoothing = landmark_smoothing
        self._landmark_smoother = LandmarkSmoother()
        # adaptive angle filter (0 Hz = off), see DisplaySmoother
        self.angle_min_cutoff_hz = ANGLE_MIN_CUTOFF_HZ
        self.angle_beta = ANGLE_BETA
        self.rotate = rotate
        self._fs = float(fps)
        self._rate_meter = RateMeter()  # frame rate for the display filters
        self.preview_width = preview_width
        self._camera: Any = None
        self._detector: Optional[PoseDetector] = None
        self._t0: Optional[float] = None

    def open(self) -> str:
        """
        Loads the model and opens the camera.

        Returns:
            Description such as "640x480 @ 30 FPS; exposure locked -11,
            white balance unsupported, focus unsupported".

        Raises:
            FileNotFoundError: pose model missing (see download_pose_model.py).
            RuntimeError: camera could not be opened.
        """
        from .camera_capture import CameraCapture
        from .simulation_renderer import SimulationRenderer

        self._detector = PoseDetector(model_path=self.model_path)
        self._detector._ensure_landmarker()
        self._camera = CameraCapture(self.source, self.width, self.height, self.fps,
                                     backend=self.backend, controls=self.controls,
                                     threaded=True, rotate=self.rotate)
        if not self._camera.start():
            self.close()
            raise RuntimeError(f"Could not open camera {self.source}.")
        self._fs = self._camera.fps or 30.0
        self._rate_meter = RateMeter()
        fs = self._fs
        self._make_filters()
        self._calculator = AngleCalculator()
        self._renderer = SimulationRenderer()
        self._fps = FpsMeter()
        self._t0 = None
        info = f"{self._camera.width}x{self._camera.height} @ {fs:.0f} FPS"
        self.control_report = self._camera.control_report
        if self.control_report is not None:
            info += f"; {self.control_report.summary()}"
        return info

    def _make_filters(self) -> None:
        # Designed for the measured rate once there is one (issue #78).
        fs = self._rate_meter.rate if self._rate_meter.ready else self._fs
        self._knee_smoother, self._ankle_smoother = (
            DisplaySmoother(self.cutoff_hz, fs, self.median_window,
                            self.angle_min_cutoff_hz, self.angle_beta) for _ in range(2))

    def set_smoothing(self, cutoff_hz: float, median_window: int = 1,
                      landmark_smoothing: bool = True,
                      angle_min_cutoff_hz: float = ANGLE_MIN_CUTOFF_HZ,
                      angle_beta: float = ANGLE_BETA) -> None:
        """
        Changes the display smoothing (0 Hz cutoff = no low-pass filter,
        median_window 1 = no spike removal, landmark_smoothing False = the
        displayed angle comes from the raw landmarks, angle_min_cutoff_hz 0 =
        no adaptive angle filter). Safe to call between reads.
        """
        self.cutoff_hz, self.median_window = cutoff_hz, median_window
        self.angle_min_cutoff_hz, self.angle_beta = angle_min_cutoff_hz, angle_beta
        if landmark_smoothing != self.landmark_smoothing:
            self._landmark_smoother.reset()
        self.landmark_smoothing = landmark_smoothing
        if self._camera is not None:
            self._make_filters()

    def read(self) -> Optional[Tuple[Dict[str, Any], np.ndarray]]:
        """
        Grabs and processes one frame.

        Returns:
            (sample, preview) or None if no frame was available.
            sample keys: t (PC perf_counter time of the frame; file position
            for a video), side, knee (raw), knee_filtered (smoothed
            landmarks, then the display filter), ankle, ankle_filtered,
            valid, ankle_valid, visibility, fps, landmarks, frame_aspect and
            world_landmarks. Angles are
            NaN when invalid. ``landmarks`` is the full pose as 33 (x, y, z, visibility)
            tuples (see landmarks_as_tuples), None if nobody was found, and
            ``frame_aspect`` is the frame width / height needed to undo the
            normalization of x and z. ``world_landmarks`` is the same pose in metres,
            centred between the hips (y down, z towards the camera) as 33
            (x, y, z, visibility) tuples, or None.
            preview: annotated RGB uint8 image, ``preview_width`` wide.

        Raises:
            RuntimeError: the camera stopped delivering frames for good.
        """
        import cv2

        if self._camera is None or self._detector is None:
            return None
        ok, frame, ts = self._camera.read_frame()
        if not ok or frame is None:
            if self._camera.failed:
                raise RuntimeError(f"camera {self.source} no longer delivers frames "
                                   "(unplugged or used by another program).")
            return None
        if self._t0 is None:
            self._t0 = ts
        h, w = frame.shape[:2]
        landmarks = self._detector.detect_landmarks(frame, int(round((ts - self._t0) * 1000)))
        smoothed = self._landmark_smoother.update(landmarks, ts - self._t0) \
            if self.landmark_smoothing else None
        result = analyze_landmarks(landmarks, self._detector, self._calculator, w, h,
                                   self.side, self.visibility, smoothed)
        knee = result.angle_deg if result else math.nan
        ankle = result.ankle_deg if result else math.nan
        rate = self._rate_meter.tick(ts)
        if self._rate_meter.ready:
            self._knee_smoother.set_rate(rate)
            self._ankle_smoother.set_rate(rate)
        knee_f = self._knee_smoother(result.angle_smoothed_deg if result else math.nan,
                                     ts - self._t0)
        ankle_f = self._ankle_smoother(result.ankle_smoothed_deg if result else math.nan,
                                       ts - self._t0)
        fps = self._fps.tick()
        sample = {
            "t": ts,
            "side": result.side if result else "",
            "knee": knee,
            "knee_filtered": knee_f,
            "ankle": ankle,
            "ankle_filtered": ankle_f,
            "valid": bool(result and result.valid),
            "ankle_valid": bool(result and result.ankle_valid),
            "visibility": result.visibility if result else 0.0,
            "fps": fps,
            "landmarks": landmarks_as_tuples(landmarks),
            "frame_aspect": w / h,
            "world_landmarks": landmarks_as_tuples(
                getattr(self._detector, "last_world_landmarks", None) if landmarks else None),
        }
        # Shrink first, then draw on the small preview: cheaper than drawing on
        # the full frame and resizing the drawing (issue #76).
        scale = self.preview_width / w
        small = cv2.resize(frame, (self.preview_width, max(1, int(h * scale))),
                           interpolation=cv2.INTER_AREA)
        _draw(small, self._renderer, scale_analysis(result, scale), knee_f, fps, ankle_f)
        return sample, cv2.cvtColor(small, cv2.COLOR_BGR2RGB)

    def close(self) -> None:
        if self._camera is not None:
            self._camera.stop()
            self._camera = None
        if self._detector is not None:
            self._detector.close()
            self._detector = None
