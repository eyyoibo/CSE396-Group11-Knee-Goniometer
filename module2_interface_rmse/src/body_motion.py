"""
Body Motion — Camera Landmarks to a Stable Skeleton for the 3D Figure

Turns the MediaPipe landmarks of one camera frame into 33 joint positions in one
fixed body frame, ready to drive the 3D character:

* **One frame.** MediaPipe's metric *world landmarks* (metres, origin between the
  hips) are used for every joint, not the normalized image landmarks, so lengths do
  not depend on where the person stands in the picture. They are converted once to
  the scene frame: x to the person's left, y up, z towards the camera (the same
  frame the mobile app's 3D character uses). The rest pose lives in that frame too.
* **Visibility hysteresis.** A joint switches to "seen" above 0.5 and back to "not
  seen" only below 0.3, so a landmark that flickers around one threshold does not
  make a limb jump.
* **Time-based smoothing.** A One Euro filter per coordinate: heavy smoothing when a
  joint is still, little lag when it moves fast. It uses the real time between
  frames, so the result does not depend on the camera frame rate.
* **Hold, then rest.** A joint that is not seen (hidden, or outside the picture)
  keeps its last position for ``HOLD_S`` and then eases to the standing rest pose
  with an exponential time constant, instead of freezing in a twisted pose.
* **Root and ground.** The figure follows the person sideways in the picture (a 3 cm
  dead band keeps a standing person's feet planted) and its lowest foot always stands
  on the floor.
* **Encoder knees.** Optionally the knee angles come from the encoders (the exact
  measurement) and the camera only gives the direction of the legs.

No Qt, no OpenCV; unit-tested with synthetic landmarks. The work is done by libkg
(core/src/body_motion.c and one_euro.c); this module only converts between Python and
C types (see shared/libkg.py).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
import math
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Sequence, Tuple

from shared import libkg

from .kg_types import SIDES, CLandmark, CLandmarks, CVec3, c_landmarks

Vec3 = Tuple[float, float, float]
Landmark = Tuple[float, float, float, float]  # x, y, z, visibility

LANDMARK_COUNT = 33
NOSE, L_EAR, R_EAR = 0, 7, 8
L_SHOULDER, R_SHOULDER = 11, 12
L_ELBOW, R_ELBOW = 13, 14
L_WRIST, R_WRIST = 15, 16
L_HIP, R_HIP = 23, 24
L_KNEE, R_KNEE = 25, 26
L_ANKLE, R_ANKLE = 27, 28
L_HEEL, R_HEEL = 29, 30
L_FOOT_INDEX, R_FOOT_INDEX = 31, 32

VIS_ON = 0.5  # a joint becomes "seen" above this visibility ...
VIS_OFF = 0.3  # ... and stays seen until it falls below this
HOLD_S = 1.0  # a joint that is not seen keeps its last position this long

ONE_EURO_MIN_CUTOFF_HZ = 1.6  # smoothing of a joint that is (nearly) still
ONE_EURO_BETA = 6.0  # how fast the cutoff opens up with the joint's speed (1/m)
ONE_EURO_D_CUTOFF_HZ = 1.0


# ---- smoothing --------------------------------------------------------------------------
class _OneEuro(ctypes.Structure):
    """kg_one_euro_t"""
    _fields_ = [("min_cutoff_hz", ctypes.c_double), ("beta", ctypes.c_double),
                ("d_cutoff_hz", ctypes.c_double), ("no_step", ctypes.c_int),
                ("primed", ctypes.c_bool), ("x", ctypes.c_double), ("dx", ctypes.c_double),
                ("t", ctypes.c_double)]


_KG_ONE_EURO_RESTART = 1  # a sample without a time step restarts the filter
_low_pass_alpha = libkg.function("kg_low_pass_alpha", ctypes.c_double, ctypes.c_double,
                                 ctypes.c_double)
_one_euro_init = libkg.function("kg_one_euro_init", ctypes.c_int, ctypes.POINTER(_OneEuro),
                                ctypes.c_double, ctypes.c_double, ctypes.c_double, ctypes.c_int)
_one_euro_reset = libkg.function("kg_one_euro_reset", None, ctypes.POINTER(_OneEuro))
_one_euro_update = libkg.function("kg_one_euro_update_dt", ctypes.c_double,
                                  ctypes.POINTER(_OneEuro), ctypes.c_double, ctypes.c_double)


def smoothing_alpha(cutoff_hz: float, dt: float) -> float:
    """Weight of the newest sample of a first-order low-pass with the given cutoff."""
    return _low_pass_alpha(cutoff_hz, dt)


class OneEuroFilter:
    """One Euro filter (Casiez et al. 2012) for one scalar, driven by real timestamps."""

    def __init__(self, min_cutoff: float = ONE_EURO_MIN_CUTOFF_HZ, beta: float = ONE_EURO_BETA,
                 d_cutoff: float = ONE_EURO_D_CUTOFF_HZ) -> None:
        self._filter = _OneEuro()
        if _one_euro_init(self._filter, min_cutoff, beta, d_cutoff,
                          _KG_ONE_EURO_RESTART) != libkg.KG_OK:
            raise ValueError("cutoffs must be > 0 and beta >= 0")

    def reset(self) -> None:
        _one_euro_reset(self._filter)

    def update(self, x: float, dt: float) -> float:
        """Filters one sample; NaN is passed through and leaves the state alone."""
        return _one_euro_update(self._filter, x, dt)


# ---- libkg ------------------------------------------------------------------------------
class _Joint(ctypes.Structure):
    """kg_motion_joint_t"""
    _fields_ = [("point", CVec3), ("gate", ctypes.c_bool), ("lost", ctypes.c_bool),
                ("lost_since", ctypes.c_double), ("filter", _OneEuro * 3)]


class _Motion(ctypes.Structure):
    """kg_body_motion_t"""
    _fields_ = [("knees_from_encoders", ctypes.c_bool), ("joint", _Joint * LANDMARK_COUNT),
                ("primed", ctypes.c_bool), ("t", ctypes.c_double), ("root_x", ctypes.c_double),
                ("ground_ready", ctypes.c_bool), ("ground", ctypes.c_double)]


_Points = CVec3 * LANDMARK_COUNT


class _Frame(ctypes.Structure):
    """kg_body_frame_t"""
    _fields_ = [("point", _Points), ("root", CVec3), ("state", ctypes.c_int),
                ("seen", ctypes.c_bool * LANDMARK_COUNT)]


_STATES = ("tracking", "holding", "resting")  # kg_motion_state_t
_P = ctypes.POINTER
_double = ctypes.c_double
_visibility_gate = libkg.function("kg_visibility_gate", ctypes.c_bool, ctypes.c_bool, _double,
                                  _double, _double)
_to_scene = libkg.function("kg_to_scene", CVec3, CVec3)
_rest_pose = libkg.function("kg_rest_pose", _P(CVec3))
_knee_flexion_deg = libkg.function("kg_knee_flexion_deg", _double, CVec3, CVec3, CVec3)
_set_knee_flexion = libkg.function("kg_set_knee_flexion", None, _P(CVec3), ctypes.c_int, _double)
_motion_init = libkg.function("kg_body_motion_init", None, _P(_Motion), ctypes.c_bool)
_motion_reset = libkg.function("kg_body_motion_reset", None, _P(_Motion))
_motion_update = libkg.function("kg_body_motion_update", None, _P(_Motion), _double,
                                _P(CLandmark), _P(CLandmark), _double, _double, _double,
                                _P(_Frame))
_synthetic_world = libkg.function("kg_synthetic_world_landmarks", None, _double, _double,
                                  ctypes.c_bool, _P(CLandmark))
_image_from_world = libkg.function("kg_image_landmarks_from_world", None, _P(CLandmark), _double,
                                   _double, _P(CLandmark))

# Standing rest pose, scene frame (metres, y up, z towards the camera, left = +x).
REST_POSE: Dict[int, Vec3] = {i: _rest_pose()[i].as_tuple() for i in range(LANDMARK_COUNT)}


def to_scene(p: Sequence[float]) -> Vec3:
    """MediaPipe world axes (x image right, y down, z away from the camera) to the scene frame."""
    return _to_scene(CVec3(*p[:3])).as_tuple()


class VisibilityGate:
    """Schmitt trigger on a landmark's visibility (on above VIS_ON, off below VIS_OFF)."""

    def __init__(self, on: float = VIS_ON, off: float = VIS_OFF) -> None:
        self.on, self.off = on, off
        self.seen = False

    def update(self, visibility: float) -> bool:
        self.seen = _visibility_gate(self.seen, visibility, self.on, self.off)
        return self.seen


# ---- the knee as a hinge ----------------------------------------------------------------
def knee_flexion_deg(hip: Vec3, knee: Vec3, ankle: Vec3) -> float:
    """Knee flexion: 0 = straight leg, growing as the shank folds back towards the thigh."""
    return _knee_flexion_deg(CVec3(*hip), CVec3(*knee), CVec3(*ankle))


def set_knee_flexion(points: List[Vec3], side: str, deg: float) -> None:
    """
    Bends one leg to exactly ``deg`` degrees of knee flexion, in place.

    The hip and knee stay where they are; the shank (knee to ankle) keeps its length and
    turns about the knee's hinge axis (the normal of the hip-knee-ankle plane, or the
    body's left-right axis for a straight leg). The heel and the foot follow the ankle as
    one rigid piece. ``deg`` is clamped to 0 .. 160.
    """
    raw = _Points(*(CVec3(*p) for p in points))
    _set_knee_flexion(raw, SIDES[side], deg)
    points[:] = [p.as_tuple() for p in raw]


# ---- the tracker ------------------------------------------------------------------------
@dataclass
class BodyFrame:
    """The skeleton for one frame (scene frame, metres, the lowest foot on y = 0)."""

    points: List[Vec3]
    root: Vec3  # where the pelvis stands (x sideways in the picture, y up, z depth)
    state: str  # "tracking", "holding" (a joint is hidden) or "resting" (nobody seen)
    seen: List[bool] = field(default_factory=list)


class BodyMotion:
    """Stateful camera-landmarks-to-skeleton converter (see the module docstring)."""

    def __init__(self, knees_from_encoders: bool = True) -> None:
        self._motion = _Motion()
        _motion_init(self._motion, knees_from_encoders)

    @property
    def knees_from_encoders(self) -> bool:
        return self._motion.knees_from_encoders

    @knees_from_encoders.setter
    def knees_from_encoders(self, enabled: bool) -> None:
        self._motion.knees_from_encoders = enabled

    def reset(self) -> None:
        """Forgets everything: the next frame starts from the rest pose."""
        _motion_reset(self._motion)

    def update(self, t: float, landmarks: Optional[Sequence[Landmark]],
               world_landmarks: Optional[Sequence[Landmark]], aspect: float,
               encoder_knees: Tuple[float, float] = (math.nan, math.nan)) -> BodyFrame:
        """
        Feeds one camera frame.

        Args:
            t: frame time in seconds (any origin, must grow).
            landmarks: the 33 normalized ``(x, y, z, visibility)`` landmarks, None = nobody.
            world_landmarks: the 33 metric world landmarks of the same frame, or None.
                Without them the normalized landmarks are used, scaled to a 1.7 m person.
            aspect: frame width / height (only used for the sideways root offset).
            encoder_knees: left and right encoder knee flexion in degrees (NaN = unknown).
        """
        image, world = c_landmarks(landmarks), c_landmarks(world_landmarks)
        if world_landmarks is not None and world is None:
            image = None  # an incomplete set: nobody
        out = _Frame()
        _motion_update(self._motion, t, image, world, aspect, *encoder_knees, out)
        return BodyFrame([p.as_tuple() for p in out.point], out.root.as_tuple(),
                         _STATES[out.state], list(out.seen))


# ---- fake landmarks for trying the app without a camera and for the tests ------------------
def synthetic_world_landmarks(left_knee_deg: float = 0.0, right_knee_deg: float = 0.0,
                              sitting: bool = False) -> List[Landmark]:
    """
    The metric MediaPipe world landmarks of a person facing the camera with the given
    knee flexion (the legs fold backwards, away from the camera), visibility 0.95.

    ``sitting`` puts the thighs horizontal (forwards) instead of vertical, so a flexion
    of 90 degrees lets the shanks hang straight down.
    """
    out = CLandmarks()
    _synthetic_world(left_knee_deg, right_knee_deg, sitting, out)
    return [lm.as_tuple() for lm in out]


def image_landmarks_from_world(world: Sequence[Landmark], aspect: float = 16.0 / 9.0,
                               frame_heights_per_metre: float = 0.45) -> List[Landmark]:
    """
    Normalized image landmarks for world landmarks, with the person in the middle of the
    frame (used when the encoders alone drive the figure and there is no camera picture).
    """
    out = CLandmarks()
    _image_from_world(c_landmarks(world), aspect, frame_heights_per_metre, out)
    return [lm.as_tuple() for lm in out]
