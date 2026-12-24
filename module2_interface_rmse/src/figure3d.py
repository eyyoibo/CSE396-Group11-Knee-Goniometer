"""
Figure 3D — pure geometry behind the 3D stick figure

No Qt, so it can be unit-tested without a display. The maths is done by libkg
(core/src/figure.c, see shared/libkg.py). The lists of bones and balls are plain Python:
nothing draws them any more, the 3D character is drawn by the web page in
``assets/sim3d`` (see figure_web_view.py). The module is kept for the ``Pose`` model and
``encoder_pose`` used by ``pose_retarget.py`` (fake landmarks of the simulated camera).

World axes (1 unit is roughly one thigh length):
* x points forward, the way the figure faces;
* y points DOWN, like a screen y, so the old side-view leg maths still applies;
* z points towards the default viewer: the left leg is the near one (+z).

The knee bends in the x-y plane (the sagittal plane) of its own leg, so the 2D
``leg_points`` maths is reused and each leg is simply moved sideways to its z.

An orbit camera (yaw, pitch, zoom) with a mild perspective turns world points
into screen points. Dragging a leg with the mouse is solved on the screen: we
look for the knee angle whose projected ankle is closest to the pointer, which
keeps working from any viewing angle.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
import math
from dataclasses import dataclass, replace
from typing import Dict, List, NamedTuple, Optional, Tuple

from shared import libkg

from .kg_types import SIDES, CVec3

Point = Tuple[float, float]
Vec3 = Tuple[float, float, float]

# ---- body proportions (world units) -----------------------------------------
# The legs are about half of the body height, like a real adult (hip height ~ 0.53 H).
THIGH, SHANK, FOOT = 0.78, 0.76, 0.30
TORSO = 1.0  # hip joint to shoulder line
HEAD_RADIUS, HEAD_RISE = 0.22, 0.32  # head centre sits HEAD_RISE above the shoulders
HIP_HALF_WIDTH = 0.12
SHOULDER_HALF_WIDTH = 0.22
CAMERA_LEG_OFFSET = 0.07  # the dashed camera leg is drawn this far outside its leg
SOLE_GAP = 0.04  # floor level below the ankle

MAX_DRAG_KNEE_DEG = 140.0  # a dragged knee cannot be bent further than this

# ---- camera -----------------------------------------------------------------
DEFAULT_YAW_DEG = 35.0  # three-quarter view, so the depth is visible at once
DEFAULT_PITCH_DEG = 12.0  # looking slightly down on the figure
MIN_PITCH_DEG, MAX_PITCH_DEG = -10.0, 75.0  # stay above the floor grid
MIN_ZOOM, MAX_ZOOM = 0.4, 3.0


# ---- libkg --------------------------------------------------------------------
class _Point(ctypes.Structure):
    """kg_point_t"""
    _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double)]

    def as_tuple(self) -> Point:
        return (self.x, self.y)


class _LegPoints(ctypes.Structure):
    """kg_leg_points_t"""
    _fields_ = [(name, _Point) for name in ("hip", "knee", "ankle", "toe")]


class _LegLengths(ctypes.Structure):
    """kg_leg_lengths_t"""
    _fields_ = [(name, ctypes.c_double) for name in ("thigh", "shank", "foot")]


_SINGLE = ("up", "lateral", "nose")  # the fields of Pose with one direction ...
_PAIRED = ("thigh", "shank", "foot", "upper_arm", "forearm")  # ... and with one per side


class CPose(ctypes.Structure):
    """kg_pose_t"""
    _fields_ = [(name, CVec3) for name in _SINGLE] + [(name, CVec3 * 2) for name in _PAIRED]


_JOINT_NAMES = ("shoulder", "elbow", "hand", "hip", "knee", "ankle", "toe")


class _Joints(ctypes.Structure):
    """kg_joints_t"""
    _fields_ = ([(name, CVec3) for name in ("top", "head", "nose")]
                + [(name, CVec3 * 2) for name in _JOINT_NAMES])


class _OrbitCamera(ctypes.Structure):
    """kg_orbit_camera_t"""
    _fields_ = [("yaw_deg", ctypes.c_double), ("pitch_deg", ctypes.c_double),
                ("zoom", ctypes.c_double), ("scale", ctypes.c_double), ("center", _Point),
                ("pivot", CVec3)]


class _Projected(ctypes.Structure):
    """kg_projected_t"""
    _fields_ = [("screen", _Point), ("depth", ctypes.c_double), ("scale", ctypes.c_double)]


_P = ctypes.POINTER
_double = ctypes.c_double
_leg_points = libkg.function("kg_leg_points", _LegPoints, _Point, _LegLengths, _double, _double,
                             ctypes.c_bool)
_distance = libkg.function("kg_distance_to_segment", _double, _Point, _Point, _Point)
_encoder_pose = libkg.function("kg_encoder_pose", CPose, _P(_double), _P(_double), ctypes.c_bool)
_pose_joints = libkg.function("kg_pose_joints", _Joints, _P(CPose))
_pose_flexion = libkg.function("kg_pose_knee_flexion_deg", _double, _P(CPose), ctypes.c_int)
_pose_ground = libkg.function("kg_pose_ground_offset", _double, _P(CPose))
_camera_reset = libkg.function("kg_orbit_camera_reset_view", None, _P(_OrbitCamera))
_camera_drag = libkg.function("kg_orbit_camera_drag", None, _P(_OrbitCamera), _double, _double,
                              _double)
_camera_zoom = libkg.function("kg_orbit_camera_zoom", None, _P(_OrbitCamera), _double)
_camera_rotate = libkg.function("kg_orbit_camera_rotate", CVec3, _P(_OrbitCamera), CVec3)
_camera_project = libkg.function("kg_orbit_camera_project", _Projected, _P(_OrbitCamera), CVec3)
_knee_from_screen = libkg.function("kg_knee_angle_from_screen", _double, _P(_OrbitCamera),
                                   _double, _Point, ctypes.c_bool)


# ---- 2D leg maths (side view) -----------------------------------------------
def leg_points(hip: Point, thigh: float, shank: float, foot: float, knee_deg: float,
               ankle_deg: float = 0.0, sitting: bool = False) -> Dict[str, Point]:
    """
    Joint positions of one leg in its own side-view plane (x forward, y down).

    Args:
        hip: hip joint position.
        thigh, shank, foot: segment lengths.
        knee_deg: knee flexion (0 = straight). NaN draws a straight leg.
        ankle_deg: + dorsiflexion / - plantarflexion. NaN = neutral.
        sitting: thigh horizontal (forward) instead of vertical.
    """
    leg = _leg_points(_Point(*hip), _LegLengths(thigh, shank, foot), knee_deg, ankle_deg, sitting)
    return {name: getattr(leg, name).as_tuple() for name in ("hip", "knee", "ankle", "toe")}


def distance_to_segment(p: Point, a: Point, b: Point) -> float:
    """Shortest distance from point ``p`` to the segment ``a``-``b``."""
    return _distance(_Point(*p), _Point(*a), _Point(*b))


# ---- orbit camera -------------------------------------------------------------
class Projected(NamedTuple):
    """A world point on the screen."""

    x: float  # screen x in pixels
    y: float  # screen y in pixels
    depth: float  # distance behind the pivot plane in body units (bigger = farther)
    scale: float  # perspective factor: 1.0 at the pivot, < 1 farther away


class Camera3D:
    """
    Orbit camera that looks at ``pivot`` and turns world points into screen points.

    ``scale`` (pixels per body unit) and ``center`` (screen position of the pivot)
    are set by the widget whenever its size changes.
    """

    def __init__(self) -> None:
        self.yaw_deg = self.pitch_deg = self.zoom = 0.0
        self.scale = 100.0
        self.center: Point = (0.0, 0.0)
        self.pivot: Vec3 = (0.0, 0.0, 0.0)
        self.reset_view()

    def raw(self) -> _OrbitCamera:
        """The camera as libkg's structure."""
        return _OrbitCamera(self.yaw_deg, self.pitch_deg, self.zoom, self.scale,
                            _Point(*self.center), CVec3(*self.pivot))

    def _take_view(self, raw: _OrbitCamera) -> None:
        self.yaw_deg, self.pitch_deg, self.zoom = raw.yaw_deg, raw.pitch_deg, raw.zoom

    def reset_view(self) -> None:
        raw = self.raw()
        _camera_reset(raw)
        self._take_view(raw)

    def orbit(self, dx_px: float, dy_px: float, deg_per_px: float = 0.5) -> None:
        """Drag right = turn the figure to the right, drag down = look from higher up."""
        raw = self.raw()
        _camera_drag(raw, dx_px, dy_px, deg_per_px)
        self._take_view(raw)

    def zoom_by(self, factor: float) -> None:
        raw = self.raw()
        _camera_zoom(raw, factor)
        self._take_view(raw)

    def rotate(self, v: Vec3) -> Vec3:
        """World vector -> camera axes (yaw around the vertical axis, then pitch)."""
        return _camera_rotate(self.raw(), CVec3(*v)).as_tuple()

    def project(self, p: Vec3) -> Projected:
        out = _camera_project(self.raw(), CVec3(*p))
        return Projected(out.screen.x, out.screen.y, out.depth, out.scale)


# ---- the figure as drawable parts ----------------------------------------------
@dataclass(frozen=True)
class Bone:
    """
    A thick line segment that may taper from ``width`` at ``a`` to ``width_end`` at ``b``.

    ``role`` is what it belongs to: skin, shirt, pants, left, right (the legs),
    camera, seat or shadow. ``part`` marks the foot, which is drawn as a shoe.
    """

    role: str
    a: Vec3
    b: Vec3
    width: float  # body units
    dashed: bool = False
    width_end: Optional[float] = None  # None = same as ``width``
    part: str = ""


@dataclass(frozen=True)
class Ball:
    """A sphere (head or joint)."""

    role: str
    center: Vec3
    radius: float  # body units


def leg_points_3d(z: float, knee_deg: float, ankle_deg: float = 0.0,
                  sitting: bool = False) -> Dict[str, Vec3]:
    """Joints of a leg whose hip is at (0, 0, z), as 3D points."""
    pts = leg_points((0.0, 0.0), THIGH, SHANK, FOOT, knee_deg, ankle_deg, sitting)
    return {name: (x, y, z) for name, (x, y) in pts.items()}


def _leg_parts(role: str, pts: Dict[str, Vec3], bones: List[Bone], balls: List[Ball]) -> None:
    """A solid leg: thick thigh, thinner shank, a shoe, and round joints."""
    bones.append(Bone(role, pts["hip"], pts["knee"], 0.20, False, 0.15))
    bones.append(Bone(role, pts["knee"], pts["ankle"], 0.14, False, 0.09))
    bones.append(Bone(role, pts["ankle"], pts["toe"], 0.10, False, 0.07, part="foot"))
    for key, radius in (("knee", 0.075), ("ankle", 0.05)):  # the thigh's round end is the hip
        balls.append(Ball(role, pts[key], radius))


# ---- small vector helpers ---------------------------------------------------------
def vadd(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def vscale(a: Vec3, k: float) -> Vec3:
    return (a[0] * k, a[1] * k, a[2] * k)


def vdot(a: Vec3, b: Vec3) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


# ---- a pose: directions only, so any source can drive the same figure -----------------
@dataclass(frozen=True)
class Pose:
    """
    Where every body segment points, as unit vectors in world axes.

    The figure is rebuilt from these directions with fixed segment lengths, so a
    noisy source (the camera) can never stretch or shrink the body. ``up`` runs
    from the hips to the shoulders, ``lateral`` from the right side to the left.
    The leg and arm dicts have the keys ``"left"`` and ``"right"``.
    """

    up: Vec3
    lateral: Vec3
    thigh: Dict[str, Vec3]  # hip -> knee
    shank: Dict[str, Vec3]  # knee -> ankle
    foot: Dict[str, Vec3]  # ankle -> toe
    upper_arm: Dict[str, Vec3]  # shoulder -> elbow
    forearm: Dict[str, Vec3]  # elbow -> hand
    nose: Vec3  # head centre -> nose

    def raw(self) -> CPose:
        """The pose as libkg's structure."""
        out = CPose()
        for name in _SINGLE:
            setattr(out, name, CVec3(*getattr(self, name)))
        for name in _PAIRED:
            for side, index in SIDES.items():
                getattr(out, name)[index] = CVec3(*getattr(self, name)[side])
        return out

    @staticmethod
    def from_raw(raw: CPose) -> "Pose":
        single = {name: getattr(raw, name).as_tuple() for name in _SINGLE}
        paired = {name: {side: getattr(raw, name)[index].as_tuple()
                         for side, index in SIDES.items()} for name in _PAIRED}
        return Pose(**single, **paired)


def encoder_pose(enc_left: float, enc_right: float, sitting: bool = False,
                 cam_side: str = "", cam_ankle: float = math.nan) -> Pose:
    """The upright figure whose knees are bent by the two encoder angles."""
    knees = (_double * 2)(enc_left, enc_right)
    ankles = (_double * 2)(*(cam_ankle if side == cam_side else 0.0 for side in SIDES))
    return Pose.from_raw(_encoder_pose(knees, ankles, sitting))


def pose_joints(pose: Pose) -> Dict[str, Vec3]:
    """
    Joint positions of a pose with the hip centre at the origin.

    Keys: ``top`` (middle of the shoulders), ``head``, ``nose`` and, for each side,
    ``<side>_shoulder`` / ``_elbow`` / ``_hand`` / ``_hip`` / ``_knee`` / ``_ankle`` / ``_toe``.
    """
    raw = _pose_joints(pose.raw())
    joints = {name: getattr(raw, name).as_tuple() for name in ("top", "head", "nose")}
    for side, index in SIDES.items():
        for name in _JOINT_NAMES:
            joints[f"{side}_{name}"] = getattr(raw, name)[index].as_tuple()
    return joints


def knee_flexion_deg(pose: Pose, role: str) -> float:
    """Knee flexion of one leg of a pose: the angle between thigh and shank directions."""
    return _pose_flexion(pose.raw(), SIDES[role])


def pose_parts(pose: Pose) -> Tuple[List[Bone], List[Ball]]:
    """Bones and balls of a figure in the given pose, with the hips at the origin."""
    bones: List[Bone] = []
    balls: List[Ball] = []
    j = pose_joints(pose)
    up, top = pose.up, j["top"]

    # pelvis and torso: wide hips, narrow waist, broad chest
    bones.append(Bone("pants", vscale(up, -0.03), vscale(up, 0.42), 0.31, False, 0.27))
    bones.append(Bone("shirt", vscale(up, 0.42), vscale(up, TORSO - 0.06), 0.27, False, 0.34))
    bones.append(Bone("shirt", j["right_shoulder"], j["left_shoulder"], 0.11))

    # neck, head and a nose, so the facing direction is visible from every side
    bones.append(Bone("skin", top, vadd(top, vscale(up, 0.14)), 0.10))
    balls.append(Ball("skin", j["head"], HEAD_RADIUS))
    balls.append(Ball("skin", j["nose"], 0.04))

    for role in ("right", "left"):
        # arms: short sleeves, bare forearms, hands
        balls.append(Ball("shirt", j[f"{role}_shoulder"], 0.075))
        bones.append(Bone("shirt", j[f"{role}_shoulder"], j[f"{role}_elbow"], 0.12, False, 0.09))
        bones.append(Bone("skin", j[f"{role}_elbow"], j[f"{role}_hand"], 0.075, False, 0.055))
        balls.append(Ball("skin", j[f"{role}_elbow"], 0.04))
        balls.append(Ball("skin", j[f"{role}_hand"], 0.05))
        _leg_parts(role, {"hip": j[f"{role}_hip"], "knee": j[f"{role}_knee"],
                          "ankle": j[f"{role}_ankle"], "toe": j[f"{role}_toe"]}, bones, balls)
    return bones, balls


def ground_offset(pose: Pose) -> float:
    """
    How far (downwards, in body units) a pose must move so its lowest foot
    stands on the floor.

    ``pose_joints`` keeps the hip centre at the origin, which is right for a
    straight standing leg only. When the knees bend (a squat, a lunge) or the body
    bends, the hips come closer to the floor, so without this shift the feet would
    hang in the air. The shift is zero for a straight, upright figure and also when
    one leg is lifted, as the other foot is then the one on the floor.
    """
    return _pose_ground(pose.raw())


def grounded_pose_parts(pose: Pose) -> Tuple[List[Bone], List[Ball]]:
    """``pose_parts`` moved down so that the lowest foot stands on the floor."""
    bones, balls = pose_parts(pose)
    dy = ground_offset(pose)

    def lower(v: Vec3) -> Vec3:
        return (v[0], v[1] + dy, v[2])

    return ([replace(b, a=lower(b.a), b=lower(b.b)) for b in bones],
            [replace(b, center=lower(b.center)) for b in balls])


def figure_parts(enc_left: float, enc_right: float, sitting: bool = False,
                 cam_side: str = "", cam_knee: float = math.nan,
                 cam_ankle: float = math.nan) -> Tuple[List[Bone], List[Ball]]:
    """
    All bones and balls of the figure in world coordinates.

    The two encoder legs are solid; the camera leg (MediaPipe knee and ankle) is
    a thin dashed leg just outside the matching encoder leg.
    """
    bones, balls = pose_parts(encoder_pose(enc_left, enc_right, sitting, cam_side, cam_ankle))

    if cam_side in ("left", "right") and math.isfinite(cam_knee):
        sign = 1.0 if cam_side == "left" else -1.0
        z = sign * (HIP_HALF_WIDTH + CAMERA_LEG_OFFSET)
        pts = leg_points_3d(z, cam_knee, cam_ankle, sitting)
        seq = [pts["hip"], pts["knee"], pts["ankle"], pts["toe"]]
        for a, b in zip(seq, seq[1:]):
            bones.append(Bone("camera", a, b, 0.04, True))

    if sitting:  # a seat under the thighs
        y, x0, x1, z0 = 0.12, -0.4, THIGH + 0.1, 0.4
        corners = [(x0, y, -z0), (x1, y, -z0), (x1, y, z0), (x0, y, z0)]
        for a, b in zip(corners, corners[1:] + corners[:1]):
            bones.append(Bone("seat", a, b, 0.02, True))
    return bones, balls


def ground_y(sitting: bool) -> float:
    """World y of the floor under the feet."""
    return (SHANK if sitting else THIGH + SHANK) + SOLE_GAP


def floor_lines(sitting: bool) -> List[Tuple[Vec3, Vec3]]:
    """A grid on the floor, so the depth of the figure is easy to see."""
    y = ground_y(sitting)
    lines: List[Tuple[Vec3, Vec3]] = []
    steps = [i * 0.5 for i in range(-2, 5)]  # -1.0 .. 2.0
    for x in steps:
        lines.append(((x, y, -1.0), (x, y, 1.0)))
    for z in (-1.0, -0.5, 0.0, 0.5, 1.0):
        lines.append(((steps[0], y, z), (steps[-1], y, z)))
    return lines


def shadow_bones(bones: List[Bone], sitting: bool) -> List[Bone]:
    """The body and leg bones flattened onto the floor."""
    y = ground_y(sitting)
    return [Bone("shadow", (b.a[0], y, b.a[2]), (b.b[0], y, b.b[2]), b.width * 0.8,
                 width_end=(b.width if b.width_end is None else b.width_end) * 0.8)
            for b in bones if b.role not in ("camera", "seat", "shadow")]


def body_height(sitting: bool) -> float:
    """Height from the top of the head to the floor, in body units."""
    return ground_y(sitting) + TORSO + HEAD_RISE + HEAD_RADIUS


def figure_pivot(sitting: bool) -> Vec3:
    """The world point the camera looks at: the middle of the figure."""
    top = -(TORSO + HEAD_RISE + HEAD_RADIUS)
    return (0.3 if sitting else 0.1, (top + ground_y(sitting)) / 2.0, 0.0)


# ---- dragging a leg on the screen ------------------------------------------------
def knee_angle_from_screen(camera: Camera3D, z: float, target: Point,
                           sitting: bool = False) -> float:
    """
    Knee flexion whose projected ankle is closest to the screen point ``target``.

    The leg stays in its own side-view plane at depth ``z``, so the result is
    always a legal angle in 0 .. MAX_DRAG_KNEE_DEG: a pointer in front of the leg
    gives a straight knee and one high above it gives the maximum bend. Works from
    every viewing angle (seen edge-on the angle is simply coarser).
    """
    return _knee_from_screen(camera.raw(), z, _Point(*target), sitting)
