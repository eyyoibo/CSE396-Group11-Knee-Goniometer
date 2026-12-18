"""
Pose Detector Module — Google MediaPipe Pose Landmarker Wrapper

Wraps the MediaPipe Pose Landmarker (BlazePose) to extract lower-extremity
anatomical landmarks (hip, knee, ankle, foot index), convert them to pixel
coordinates, evaluate visibility thresholds and pick the leg that faces the
camera.

MediaPipe API note
------------------
Recent MediaPipe releases (0.10.30 and later, 1.x) no longer ship the legacy
``mp.solutions.pose`` API. This module therefore uses the MediaPipe Tasks API
(``mediapipe.tasks.python.vision.PoseLandmarker``), which needs a ``.task``
model file. Download it once with::

    python scripts/download_pose_model.py

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

from dataclasses import dataclass
from pathlib import Path
from typing import Any, Dict, Optional, Sequence, Tuple

import numpy as np

from .landmark_filter import VisibilityGate

# Default model location: module3_mediapipe_simulation/models/<file>
MODELS_DIR = Path(__file__).resolve().parent.parent / "models"
DEFAULT_MODEL_FILE = "pose_landmarker_full.task"
DEFAULT_MODEL_PATH = MODELS_DIR / DEFAULT_MODEL_FILE


@dataclass
class LandmarkPoint:
    """
    A single 2D anatomical landmark.

    ``x`` and ``y`` are MediaPipe NORMALIZED image coordinates in [0, 1]
    (``x`` divided by image width, ``y`` divided by image height). They must
    be converted to pixels with :func:`to_pixels` before any angle is
    computed, because on a non-square frame the two axes have different
    scales.
    """

    x: float
    y: float
    visibility: float


def to_pixels(point: LandmarkPoint, width: int, height: int) -> Tuple[float, float]:
    """
    Converts a normalized landmark to pixel coordinates.

        x_px = x * width,  y_px = y * height

    Args:
        point: Landmark with normalized coordinates.
        width: Frame width in pixels.
        height: Frame height in pixels.

    Returns:
        (x_px, y_px) as floats (not rounded, to keep sub-pixel precision for
        the angle calculation).
    """
    return (point.x * width, point.y * height)


class PoseDetector:
    """
    MediaPipe Pose Landmarker wrapper for sagittal lower-limb tracking.

    Frames are processed in VIDEO running mode, which reuses tracking between
    consecutive frames and requires strictly increasing timestamps.
    """

    LANDMARK_LEFT_HIP = 23
    LANDMARK_RIGHT_HIP = 24
    LANDMARK_LEFT_KNEE = 25
    LANDMARK_RIGHT_KNEE = 26
    LANDMARK_LEFT_ANKLE = 27
    LANDMARK_RIGHT_ANKLE = 28
    LANDMARK_LEFT_FOOT_INDEX = 31
    LANDMARK_RIGHT_FOOT_INDEX = 32

    def __init__(
        self,
        model_path: Optional[str] = None,
        min_detection_confidence: float = 0.5,
        min_tracking_confidence: float = 0.5,
        side_switch_margin: float = 0.15,
        side_switch_frames: int = 15,
        visibility_hysteresis: float = 0.2,
    ) -> None:
        """
        Args:
            model_path: Path to a ``pose_landmarker_*.task`` file. Defaults to
                ``module3_mediapipe_simulation/models/pose_landmarker_full.task``.
            min_detection_confidence: Minimum pose detection confidence.
            min_tracking_confidence: Minimum tracking confidence between frames.
            side_switch_margin: Hysteresis for :meth:`select_camera_facing_side`;
                the other leg must be this much more visible (mean visibility)
                before the selected side changes.
            side_switch_frames: ...and it must stay that much more visible for
                this many consecutive frames (0.5 s at 30 FPS), so a single
                noisy frame cannot flip the measured leg.
            visibility_hysteresis: For :meth:`check_visibility` with a
                ``key``: a group that is valid stays valid until its lowest
                visibility falls this far below the threshold (0.6 -> 0.4).
        """
        self.model_path = Path(model_path) if model_path else DEFAULT_MODEL_PATH
        self.min_detection_confidence = min_detection_confidence
        self.min_tracking_confidence = min_tracking_confidence
        self.side_switch_margin = side_switch_margin
        self.side_switch_frames = max(1, side_switch_frames)
        self.visibility_hysteresis = visibility_hysteresis
        self._gates: Dict[float, VisibilityGate] = {}  # one per threshold
        self._switch_votes = 0
        self._landmarker: Any = None
        self._last_timestamp_ms: int = -1
        self._current_side: Optional[str] = None
        # Metric, hip-centred landmarks of the last detect_landmarks() call (None = no person).
        self.last_world_landmarks: Optional[Sequence[Any]] = None

    # ------------------------------------------------------------------
    # MediaPipe inference
    # ------------------------------------------------------------------
    def _ensure_landmarker(self) -> None:
        """Creates the MediaPipe landmarker on first use (lazy import)."""
        if self._landmarker is not None:
            return
        if not self.model_path.is_file():
            raise FileNotFoundError(
                f"Pose model not found at '{self.model_path}'. "
                "Run 'python scripts/download_pose_model.py' once, or pass "
                "model_path=... to PoseDetector."
            )

        from mediapipe.tasks.python import BaseOptions, vision

        options = vision.PoseLandmarkerOptions(
            base_options=BaseOptions(model_asset_path=str(self.model_path)),
            running_mode=vision.RunningMode.VIDEO,
            num_poses=1,
            min_pose_detection_confidence=self.min_detection_confidence,
            min_pose_presence_confidence=self.min_detection_confidence,
            min_tracking_confidence=self.min_tracking_confidence,
        )
        self._landmarker = vision.PoseLandmarker.create_from_options(options)

    def detect_landmarks(
        self,
        frame_bgr: np.ndarray,
        timestamp_ms: int,
    ) -> Optional[Sequence[Any]]:
        """
        Processes a BGR video frame and extracts full-body pose landmarks.

        Args:
            frame_bgr: OpenCV BGR image (H x W x 3, uint8).
            timestamp_ms: Frame timestamp in milliseconds. Must increase from
                frame to frame (MediaPipe VIDEO mode requirement); equal or
                decreasing values are nudged forward by 1 ms.

        Returns:
            The 33 normalized landmarks of the detected person (objects with
            ``x``, ``y``, ``visibility``), or None if no person was found. The metric
            world landmarks of the same frame (metres, origin at the hip centre, y down)
            are left in ``last_world_landmarks``.
        """
        import cv2
        import mediapipe as mp

        self._ensure_landmarker()

        timestamp_ms = int(timestamp_ms)
        if timestamp_ms <= self._last_timestamp_ms:
            timestamp_ms = self._last_timestamp_ms + 1
        self._last_timestamp_ms = timestamp_ms

        frame_rgb = cv2.cvtColor(frame_bgr, cv2.COLOR_BGR2RGB)
        image = mp.Image(image_format=mp.ImageFormat.SRGB, data=frame_rgb)
        result = self._landmarker.detect_for_video(image, timestamp_ms)

        world = getattr(result, "pose_world_landmarks", None)
        self.last_world_landmarks = world[0] if world else None

        if not result.pose_landmarks:
            self.last_world_landmarks = None
            return None
        return result.pose_landmarks[0]

    def close(self) -> None:
        """Releases the MediaPipe landmarker."""
        if self._landmarker is not None:
            self._landmarker.close()
            self._landmarker = None

    # ------------------------------------------------------------------
    # Landmark helpers (pure functions of the landmark list; unit-tested)
    # ------------------------------------------------------------------
    @staticmethod
    def _point(landmarks: Sequence[Any], index: int) -> LandmarkPoint:
        lm = landmarks[index]
        visibility = getattr(lm, "visibility", None)
        return LandmarkPoint(
            x=float(lm.x),
            y=float(lm.y),
            visibility=float(visibility) if visibility is not None else 0.0,
        )

    def _indices(self, side: str) -> Tuple[int, int, int, int]:
        side = side.lower()
        if side == "left":
            return (
                self.LANDMARK_LEFT_HIP,
                self.LANDMARK_LEFT_KNEE,
                self.LANDMARK_LEFT_ANKLE,
                self.LANDMARK_LEFT_FOOT_INDEX,
            )
        if side == "right":
            return (
                self.LANDMARK_RIGHT_HIP,
                self.LANDMARK_RIGHT_KNEE,
                self.LANDMARK_RIGHT_ANKLE,
                self.LANDMARK_RIGHT_FOOT_INDEX,
            )
        raise ValueError(f"Invalid side '{side}'. Must be 'left' or 'right'.")

    def get_knee_landmarks(
        self,
        landmarks: Sequence[Any],
        side: str = "left",
    ) -> Tuple[LandmarkPoint, LandmarkPoint, LandmarkPoint]:
        """
        Extracts Hip, Knee and Ankle landmarks for the specified side.

        Args:
            landmarks: MediaPipe landmark list (33 entries).
            side: Target limb side ('left' or 'right'), i.e. the subject's
                anatomical left/right.

        Returns:
            Tuple of (hip, knee, ankle) LandmarkPoint instances in normalized
            coordinates.
        """
        hip_idx, knee_idx, ankle_idx, _ = self._indices(side)
        return (
            self._point(landmarks, hip_idx),
            self._point(landmarks, knee_idx),
            self._point(landmarks, ankle_idx),
        )

    def get_foot_index_landmark(
        self, landmarks: Sequence[Any], side: str = "left"
    ) -> LandmarkPoint:
        """
        Extracts the foot index (toe) landmark for the specified side, needed
        for the ankle angle.
        """
        return self._point(landmarks, self._indices(side)[3])

    def select_camera_facing_side(self, landmarks: Sequence[Any]) -> str:
        """
        Picks the leg that faces the camera in a sagittal (side) view.

        With a single side camera the far leg is partly hidden, so its
        landmark visibility scores are lower. The side with the higher mean
        visibility of hip, knee and ankle is selected. To avoid flickering
        between sides from frame to frame, the current side is kept unless the
        other side is more visible by at least ``side_switch_margin`` for
        ``side_switch_frames`` consecutive frames.

        Returns:
            'left' or 'right' (the subject's anatomical side).
        """
        scores = {}
        for side in ("left", "right"):
            points = self.get_knee_landmarks(landmarks, side)
            scores[side] = sum(p.visibility for p in points) / len(points)

        best = "left" if scores["left"] >= scores["right"] else "right"
        if self._current_side is None:
            self._current_side = best
        elif best != self._current_side and \
                scores[best] - scores[self._current_side] >= self.side_switch_margin:
            self._switch_votes += 1
            if self._switch_votes >= self.side_switch_frames:
                self._current_side = best
                self._switch_votes = 0
        else:
            self._switch_votes = 0
        return self._current_side

    def check_visibility(
        self,
        landmarks: Tuple[LandmarkPoint, ...],
        threshold: float = 0.6,
        key: Optional[str] = None,
    ) -> bool:
        """
        Checks whether all specified landmarks are visible enough.

        Without ``key`` this is a plain threshold. With ``key`` (a name for
        the group, e.g. "left knee") it has hysteresis: the group becomes
        valid when every landmark reaches ``threshold`` and stays valid until
        one falls below ``threshold - visibility_hysteresis``, so a score
        hovering around the threshold does not flicker (issue #77).

        Returns:
            True if the group counts as visible.
        """
        if key is None:
            return all(lm.visibility >= threshold for lm in landmarks)
        gate = self._gates.get(threshold)
        if gate is None:
            gate = VisibilityGate(threshold, max(0.0, threshold - self.visibility_hysteresis))
            self._gates[threshold] = gate
        return gate.update(key, (lm.visibility for lm in landmarks))

    def reset_visibility(self) -> None:
        """Forgets the hysteresis state (e.g. the person left the picture)."""
        for gate in self._gates.values():
            gate.reset()
