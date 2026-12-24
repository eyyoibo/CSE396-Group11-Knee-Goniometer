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

No Qt, no OpenCV; unit-tested with synthetic landmarks. The One Euro filter is
libkg's (core/src/one_euro.c, see shared/libkg.py).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
import math
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Sequence, Tuple

from shared import libkg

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
FRAME_MARGIN = 0.02  # a joint closer than this to the picture edge counts as outside
HOLD_S = 1.0  # a joint that is not seen keeps its last position this long ...
EASE_TAU_S = 0.45  # ... then eases to the rest pose: 99 % of the way after ~2 s
MIN_KNEE_DEG, MAX_KNEE_DEG = 0.0, 160.0  # the knee is a hinge: it cannot bend backwards

ONE_EURO_MIN_CUTOFF_HZ = 1.6  # smoothing of a joint that is (nearly) still
ONE_EURO_BETA = 6.0  # how fast the cutoff opens up with the joint's speed (1/m)
ONE_EURO_D_CUTOFF_HZ = 1.0
ROOT_TAU_S = 0.12
ROOT_DEADBAND_M = 0.03  # sideways movement below this is detector jitter: the feet stay planted
GROUND_TAU_S = 0.12
MAX_DT_S = 0.5  # a longer gap between frames is treated as this long

# Standing rest pose, scene frame (metres, y up, z towards the camera, left = +x).
REST_POSE: Dict[int, Vec3] = {
    NOSE: (0.0, 0.62, 0.09), L_EAR: (0.08, 0.62, 0.0), R_EAR: (-0.08, 0.62, 0.0),
    L_SHOULDER: (0.19, 0.50, 0.0), R_SHOULDER: (-0.19, 0.50, 0.0),
    L_ELBOW: (0.22, 0.20, 0.0), R_ELBOW: (-0.22, 0.20, 0.0),
    L_WRIST: (0.24, -0.06, 0.0), R_WRIST: (-0.24, -0.06, 0.0),
    L_HIP: (0.09, 0.0, 0.0), R_HIP: (-0.09, 0.0, 0.0),
    L_KNEE: (0.09, -0.44, 0.0), R_KNEE: (-0.09, -0.44, 0.0),
    L_ANKLE: (0.09, -0.86, 0.0), R_ANKLE: (-0.09, -0.86, 0.0),
    L_HEEL: (0.09, -0.90, -0.05), R_HEEL: (-0.09, -0.90, -0.05),
    L_FOOT_INDEX: (0.09, -0.90, 0.14), R_FOOT_INDEX: (-0.09, -0.90, 0.14),
}
# The remaining MediaPipe landmarks (eyes, mouth, fingers) are not needed by the rig:
# they follow the nose or the wrist in the rest pose.
for _idx in range(LANDMARK_COUNT):
    if _idx not in REST_POSE:
        _anchor = (NOSE if _idx <= 10 else
                   L_WRIST if _idx in (17, 19, 21) else R_WRIST)
        REST_POSE[_idx] = REST_POSE[_anchor]


# ---- small vector helpers ---------------------------------------------------------------
def _add(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _sub(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _mul(a: Vec3, k: float) -> Vec3:
    return (a[0] * k, a[1] * k, a[2] * k)


def _dot(a: Vec3, b: Vec3) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a: Vec3, b: Vec3) -> Vec3:
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _len(a: Vec3) -> float:
    return math.sqrt(_dot(a, a))


def _unit(a: Vec3, fallback: Vec3 = (0.0, -1.0, 0.0)) -> Vec3:
    n = _len(a)
    return fallback if n < 1e-9 else _mul(a, 1.0 / n)


def _rotate_about(v: Vec3, axis: Vec3, deg: float) -> Vec3:
    """Rodrigues rotation of ``v`` about the unit ``axis``."""
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return _add(_add(_mul(v, c), _mul(_cross(axis, v), s)), _mul(axis, _dot(axis, v) * (1.0 - c)))


def to_scene(p: Sequence[float]) -> Vec3:
    """MediaPipe world axes (x image right, y down, z away from the camera) to the scene frame."""
    return (float(p[0]), -float(p[1]), -float(p[2]))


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


def ease_towards(current: Vec3, target: Vec3, dt: float, tau: float) -> Vec3:
    """Moves ``current`` towards ``target`` with an exponential time constant ``tau`` seconds."""
    weight = 1.0 - math.exp(-dt / tau)
    return _add(current, _mul(_sub(target, current), weight))


class VisibilityGate:
    """Schmitt trigger on a landmark's visibility (on above VIS_ON, off below VIS_OFF)."""

    def __init__(self, on: float = VIS_ON, off: float = VIS_OFF) -> None:
        self.on, self.off = on, off
        self.seen = False

    def update(self, visibility: float) -> bool:
        if self.seen:
            self.seen = visibility >= self.off
        else:
            self.seen = visibility >= self.on
        return self.seen


# ---- the knee as a hinge ----------------------------------------------------------------
def knee_flexion_deg(hip: Vec3, knee: Vec3, ankle: Vec3) -> float:
    """Knee flexion: 0 = straight leg, growing as the shank folds back towards the thigh."""
    thigh = _unit(_sub(knee, hip))
    shank = _unit(_sub(ankle, knee))
    return math.degrees(math.acos(max(-1.0, min(1.0, _dot(thigh, shank)))))


def set_knee_flexion(points: List[Vec3], side: str, deg: float) -> None:
    """
    Bends one leg to exactly ``deg`` degrees of knee flexion, in place.

    The hip and knee stay where they are; the shank (knee to ankle) keeps its length and
    turns about the knee's hinge axis (the normal of the hip-knee-ankle plane, or the
    body's left-right axis for a straight leg). The heel and the foot follow the ankle as
    one rigid piece. ``deg`` is clamped to 0 .. 160.
    """
    hip_i, knee_i, ankle_i, heel_i, toe_i = ((L_HIP, L_KNEE, L_ANKLE, L_HEEL, L_FOOT_INDEX)
                                             if side == "left" else
                                             (R_HIP, R_KNEE, R_ANKLE, R_HEEL, R_FOOT_INDEX))
    deg = min(MAX_KNEE_DEG, max(MIN_KNEE_DEG, deg))
    hip, knee, ankle = points[hip_i], points[knee_i], points[ankle_i]
    thigh = _unit(_sub(knee, hip))
    shank_vec = _sub(ankle, knee)
    length = _len(shank_vec)
    shank = _unit(shank_vec, thigh)
    axis = _cross(thigh, shank)
    if _len(axis) < 1e-6:  # straight leg: the knee hinge is the body's left-right axis
        axis = (1.0, 0.0, 0.0)
    axis = _unit(axis, (1.0, 0.0, 0.0))
    if axis[0] < 0.0:  # a knee only folds backwards: +x axis turns a standing shank away
        axis = _mul(axis, -1.0)  # from the camera (towards -z)
    new_shank = _unit(_rotate_about(thigh, axis, deg))
    new_ankle = _add(knee, _mul(new_shank, length))
    # turn the foot with the shank (the angle between old and new shank directions)
    old_dir, new_dir = shank, new_shank
    rot_axis = _cross(old_dir, new_dir)
    if _len(rot_axis) > 1e-9:
        rot_axis = _unit(rot_axis)
        turn = math.degrees(math.acos(max(-1.0, min(1.0, _dot(old_dir, new_dir)))))
        for idx in (heel_i, toe_i):
            rel = _sub(points[idx], ankle)
            points[idx] = _add(new_ankle, _rotate_about(rel, rot_axis, turn))
    else:
        for idx in (heel_i, toe_i):
            points[idx] = _add(new_ankle, _sub(points[idx], ankle))
    points[ankle_i] = new_ankle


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
        self.knees_from_encoders = knees_from_encoders
        self._gates = [VisibilityGate() for _ in range(LANDMARK_COUNT)]
        self._filters = [[OneEuroFilter() for _ in range(3)] for _ in range(LANDMARK_COUNT)]
        self.reset()

    def reset(self) -> None:
        """Forgets everything: the next frame starts from the rest pose."""
        for gate in self._gates:
            gate.seen = False
        for triple in self._filters:
            for f in triple:
                f.reset()
        self._points: List[Vec3] = [REST_POSE[i] for i in range(LANDMARK_COUNT)]
        self._lost_since: List[Optional[float]] = [0.0] * LANDMARK_COUNT
        self._t: Optional[float] = None
        self._root_x = 0.0
        self._ground = 0.0
        self._ground_ready = False

    @staticmethod
    def _inside(lm: Landmark) -> bool:
        return (FRAME_MARGIN <= lm[0] <= 1.0 - FRAME_MARGIN
                and FRAME_MARGIN <= lm[1] <= 1.0 - FRAME_MARGIN)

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
        dt = MAX_DT_S if self._t is None else min(MAX_DT_S, max(1e-3, t - self._t))
        self._t = t
        source = world_landmarks if world_landmarks is not None else self._fallback_world(
            landmarks, aspect)
        person = landmarks is not None and source is not None and len(source) >= LANDMARK_COUNT
        seen = [False] * LANDMARK_COUNT
        for i in range(LANDMARK_COUNT):
            if person:
                ok = self._gates[i].update(float(landmarks[i][3]))  # type: ignore[index]
                # a joint without a finite position is treated like a hidden one
                seen[i] = (ok and self._inside(landmarks[i])  # type: ignore[index]
                           and all(math.isfinite(c) for c in source[i][:3]))  # type: ignore[index]
            else:
                self._gates[i].seen = False
            if seen[i]:
                target = to_scene(source[i])  # type: ignore[index]
                self._lost_since[i] = None
                self._points[i] = tuple(  # type: ignore[assignment]
                    self._filters[i][k].update(target[k], dt) for k in range(3))
            else:
                if self._lost_since[i] is None:
                    self._lost_since[i] = t
                if t - self._lost_since[i] > HOLD_S:
                    self._points[i] = ease_towards(self._points[i], REST_POSE[i], dt, EASE_TAU_S)
                    for f in self._filters[i]:
                        f.reset()

        points = list(self._points)
        if self.knees_from_encoders:
            for side, deg in (("left", encoder_knees[0]), ("right", encoder_knees[1])):
                if math.isfinite(deg):
                    set_knee_flexion(points, side, deg)

        root = self._root_and_ground(points, landmarks if person else None, aspect, dt)
        shifted = [_add(p, (0.0, root[1], 0.0)) for p in points]
        if not person:
            state = "resting"
        elif all(seen[i] for i in (L_HIP, R_HIP, L_KNEE, R_KNEE, L_ANKLE, R_ANKLE)):
            state = "tracking"
        else:
            state = "holding"
        return BodyFrame(shifted, root, state, seen)

    # ---- helpers -------------------------------------------------------------------------
    @staticmethod
    def _fallback_world(landmarks: Optional[Sequence[Landmark]],
                        aspect: float) -> Optional[List[Landmark]]:
        """Approximate world landmarks from the image ones: 1.7 m person = 0.9 frame heights."""
        if landmarks is None:
            return None
        metres = 1.7 / 0.9
        hx = (landmarks[L_HIP][0] + landmarks[R_HIP][0]) / 2.0
        hy = (landmarks[L_HIP][1] + landmarks[R_HIP][1]) / 2.0
        return [((x - hx) * aspect * metres, (y - hy) * metres, z * aspect * metres, v)
                for (x, y, z, v) in landmarks]

    def _root_and_ground(self, points: List[Vec3], landmarks: Optional[Sequence[Landmark]],
                         aspect: float, dt: float) -> Vec3:
        """Sideways root offset (follows the person in the picture) and the floor height."""
        if landmarks is not None and self._gates[L_HIP].seen and self._gates[R_HIP].seen:
            torso_m = _len(_sub(points[L_SHOULDER], points[L_HIP]))
            torso_n = abs(landmarks[L_SHOULDER][1] - landmarks[L_HIP][1])
            if torso_m > 1e-3 and torso_n > 1e-3:
                metres_per_unit = torso_m / torso_n
                # The camera picture is not mirrored: a person facing the camera has their left
                # on the image's right, so image x grows towards the scene's +x (the person's
                # left), which is also to the right of the 3D view.
                target = ((landmarks[L_HIP][0] + landmarks[R_HIP][0]) / 2.0 - 0.5) \
                    * aspect * metres_per_unit
                # Stance lock: a standing person's hips wobble by a few centimetres in the
                # picture; the figure only walks sideways once the offset is clearly real
                # (then it follows the person minus the dead band, so there is no jump).
                error = target - self._root_x
                if abs(error) > ROOT_DEADBAND_M:
                    goal = self._root_x + error - math.copysign(ROOT_DEADBAND_M, error)
                    self._root_x += (goal - self._root_x) * (1.0 - math.exp(-dt / ROOT_TAU_S))
        low = min(points[i][1] for i in (L_ANKLE, R_ANKLE, L_HEEL, R_HEEL,
                                         L_FOOT_INDEX, R_FOOT_INDEX))
        target_ground = -low
        if not self._ground_ready:
            self._ground, self._ground_ready = target_ground, True
        else:
            self._ground += (target_ground - self._ground) * (1.0 - math.exp(-dt / GROUND_TAU_S))
        return (self._root_x, self._ground, 0.0)


# ---- fake landmarks for trying the app without a camera and for the tests ------------------
def synthetic_world_landmarks(left_knee_deg: float = 0.0, right_knee_deg: float = 0.0,
                              sitting: bool = False) -> List[Landmark]:
    """
    The metric MediaPipe world landmarks of a person facing the camera with the given
    knee flexion (the legs fold backwards, away from the camera), visibility 0.95.

    ``sitting`` puts the thighs horizontal (forwards) instead of vertical, so a flexion
    of 90 degrees lets the shanks hang straight down.
    """
    scene = [REST_POSE[i] for i in range(LANDMARK_COUNT)]
    if sitting:
        for hip_i, knee_i, ankle_i, heel_i, toe_i in (
                (L_HIP, L_KNEE, L_ANKLE, L_HEEL, L_FOOT_INDEX),
                (R_HIP, R_KNEE, R_ANKLE, R_HEEL, R_FOOT_INDEX)):
            hip = scene[hip_i]
            thigh = REST_POSE[hip_i][1] - REST_POSE[knee_i][1]
            shank = REST_POSE[knee_i][1] - REST_POSE[ankle_i][1]
            scene[knee_i] = (hip[0], hip[1], hip[2] + thigh)
            scene[ankle_i] = (hip[0], hip[1], hip[2] + thigh + shank)
            scene[heel_i] = _add(scene[ankle_i], (0.0, -0.04, -0.05))
            scene[toe_i] = _add(scene[ankle_i], (0.0, -0.04, 0.14))
    set_knee_flexion(scene, "left", left_knee_deg)
    set_knee_flexion(scene, "right", right_knee_deg)
    return [(p[0], -p[1], -p[2], 0.95) for p in scene]


def image_landmarks_from_world(world: Sequence[Landmark], aspect: float = 16.0 / 9.0,
                               frame_heights_per_metre: float = 0.45) -> List[Landmark]:
    """
    Normalized image landmarks for world landmarks, with the person in the middle of the
    frame (used when the encoders alone drive the figure and there is no camera picture).
    """
    k = frame_heights_per_metre
    return [(0.5 + x * k / aspect, 0.5 + y * k, 0.0, v) for (x, y, _z, v) in world]
