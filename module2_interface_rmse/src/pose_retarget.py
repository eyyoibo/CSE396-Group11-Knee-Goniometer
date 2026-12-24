"""
Pose Retarget — Camera Landmarks to the 3D Figure

Turns the 33 MediaPipe pose landmarks of one camera frame into a ``Pose`` (the
direction of every body segment, see figure3d.py), so the 3D figure copies what
the camera sees.

Only directions are taken from the camera. The figure keeps its own fixed segment
lengths, so a noisy landmark can bend a limb but never stretch or shrink it, and
the figure stays in the middle of its view whatever the person does in the frame.

Landmarks are ``(x, y, z, visibility)``: x and y normalized to the frame width and
height, z the depth relative to the hips (smaller = closer to the camera) on
about the same scale as x. They become world axes like this: x to the right of
the image, y down, z towards the viewer, so the default camera view of the figure
matches the camera image.

A segment whose two landmarks are not visible keeps its last direction. A light
exponential smoothing calms the frame-to-frame jitter of the detector.

No Qt, no OpenCV; unit-tested with fake landmarks. The work is done by libkg
(core/src/retarget.c); this module only converts between Python and C types (see
shared/libkg.py).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
import time
from typing import Dict, List, Optional, Sequence, Tuple

from shared import libkg

from .figure3d import CPose, Pose
from .kg_types import SIDES, CLandmark, CLandmarks, c_landmarks

Landmark = Tuple[float, float, float, float]  # x, y, z, visibility

LANDMARK_COUNT = 33
NOSE, L_EAR, R_EAR = 0, 7, 8
L_SHOULDER, R_SHOULDER = 11, 12
L_ELBOW, R_ELBOW = 13, 14
L_WRIST, R_WRIST = 15, 16
L_HIP, R_HIP = 23, 24
L_KNEE, R_KNEE = 25, 26
L_ANKLE, R_ANKLE = 27, 28
L_FOOT_INDEX, R_FOOT_INDEX = 31, 32

# A leg is only followed when its hip, knee and ankle are all inside the frame and seen
# at least this well. Just below this a part of the body is hidden (a squatting person's
# hips behind the knees): the leg then keeps its last direction.
LEG_MIN_VISIBILITY = 0.4
LEG_HOLD_S = 1.0  # a leg that is out of the frame keeps its last direction this long ...
LEG_EASE_S = 1.0  # ... then is 99 % of the way back to standing straight after this long
DEPTH_GAIN = 0.5  # < 1 flattens the noisy depth estimate of a single camera
DEFAULT_SMOOTHING = 0.5  # weight of the newest frame: 1 = no smoothing


# ---- libkg ------------------------------------------------------------------------
class _Tracker(ctypes.Structure):
    """kg_pose_tracker_t"""
    _fields_ = [("smoothing", ctypes.c_double), ("depth_gain", ctypes.c_double),
                ("primed", ctypes.c_bool), ("pose", CPose), ("last_time", ctypes.c_double),
                ("lost", ctypes.c_bool * 2), ("lost_since", ctypes.c_double * 2)]


_P = ctypes.POINTER
_double = ctypes.c_double
_out_of_frame = libkg.function("kg_leg_out_of_frame", ctypes.c_bool, _P(CLandmark), ctypes.c_int)
_is_seen = libkg.function("kg_leg_is_seen", ctypes.c_bool, _P(CLandmark), ctypes.c_int)
_from_landmarks = libkg.function("kg_pose_from_landmarks", CPose, _P(CLandmark), _double,
                                 _P(CPose), _double)
_blend_poses = libkg.function("kg_blend_poses", CPose, _P(CPose), _P(CPose), _double)
_tracker_init = libkg.function("kg_pose_tracker_init", None, _P(_Tracker), _double, _double)
_tracker_reset = libkg.function("kg_pose_tracker_reset", None, _P(_Tracker))
_tracker_update = libkg.function("kg_pose_tracker_update", None, _P(_Tracker), _P(CLandmark),
                                 _double, _double)
_synthetic = libkg.function("kg_synthetic_landmarks", None, _P(CPose), _double, _double,
                            _P(CLandmark))


# ---- landmarks -> pose ------------------------------------------------------------
def leg_out_of_frame(landmarks: Optional[Sequence[Landmark]], role: str) -> bool:
    """True if the hip, knee or ankle of this leg lies outside the camera frame."""
    raw = c_landmarks(landmarks)
    return raw is not None and _out_of_frame(raw, SIDES[role])


def leg_is_seen(landmarks: Optional[Sequence[Landmark]], role: str) -> bool:
    """True if this leg ("left" / "right") is in the frame and its joints are seen."""
    raw = c_landmarks(landmarks)
    return raw is not None and _is_seen(raw, SIDES[role])


def pose_from_landmarks(landmarks: Optional[Sequence[Landmark]], aspect: float,
                        previous: Optional[Pose] = None,
                        depth_gain: float = 1.0) -> Optional[Pose]:
    """
    Pose of one frame, or None if there are no landmarks.

    Args:
        landmarks: 33 ``(x, y, z, visibility)`` tuples.
        aspect: frame width / height, to undo the normalization of x and z.
        previous: pose used for every segment that is not visible (default: standing).
        depth_gain: scales the depth (z) of the landmarks; below 1 it calms the noisy depth
            estimate of a single camera (PoseTracker uses DEPTH_GAIN).
    """
    raw = c_landmarks(landmarks)
    if raw is None:
        return None
    base = previous.raw() if previous is not None else None
    return Pose.from_raw(_from_landmarks(raw, aspect, base, depth_gain))


# ---- smoothing --------------------------------------------------------------------
def blend_poses(old: Pose, new: Pose, weight: float) -> Pose:
    """Directions moved ``weight`` (0..1) of the way from ``old`` to ``new``."""
    return Pose.from_raw(_blend_poses(old.raw(), new.raw(), weight))


class PoseTracker:
    """
    Frame after frame: landmarks in, smoothed pose out.

    A leg that is not seen (see ``leg_is_seen``) keeps its last direction. If it is out of
    the frame (a person standing close to the camera), the detector only guesses it, so after
    ``LEG_HOLD_S`` seconds it eases back to standing straight instead of freezing in a
    pose nobody can see. A leg that is merely hidden (squatting) stays where it was, and a
    leg that is seen again follows the camera at once.
    """

    def __init__(self, smoothing: float = DEFAULT_SMOOTHING,
                 depth_gain: float = DEPTH_GAIN) -> None:
        self._tracker = _Tracker()
        _tracker_init(self._tracker, smoothing, depth_gain)

    @property
    def _lost_since(self) -> Dict[str, Optional[float]]:
        """When each leg left the frame, None while it is inside."""
        return {side: self._tracker.lost_since[i] if self._tracker.lost[i] else None
                for side, i in SIDES.items()}

    def reset(self) -> None:
        _tracker_reset(self._tracker)

    def update(self, landmarks: Optional[Sequence[Landmark]], aspect: float,
               now: Optional[float] = None) -> Optional[Pose]:
        """The smoothed pose, or None if this frame has no landmarks."""
        raw = c_landmarks(landmarks)
        if raw is None:
            return None
        _tracker_update(self._tracker, raw, aspect, time.monotonic() if now is None else now)
        return Pose.from_raw(self._tracker.pose)


# ---- fake landmarks for trying the app without a camera -----------------------------------
def synthetic_landmarks(pose: Pose, aspect: float = 16.0 / 9.0,
                        facing: float = 1.0) -> List[Landmark]:
    """
    The 33 landmarks a camera would report for ``pose`` (the inverse of
    pose_from_landmarks), with the person in the middle of the frame.

    Used by the simulated camera and by the tests. ``facing`` = -1 mirrors the
    person so that they look to the left of the image.
    """
    out = CLandmarks()
    _synthetic(pose.raw(), aspect, facing, out)
    return [lm.as_tuple() for lm in out]
