"""
Figure 3D — pure geometry behind the 3D stick figure

Everything here is plain Python (no Qt), so it can be unit-tested without a
display. It is kept for the ``Pose`` model and ``encoder_pose`` used by ``pose_retarget.py``
(fake landmarks of the simulated camera); the 3D character itself is drawn by the web page
in ``assets/sim3d`` (see figure_web_view.py).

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

import math
from dataclasses import dataclass, replace
from typing import Dict, List, NamedTuple, Optional, Tuple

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
PERSPECTIVE_DISTANCE = 7.0  # camera distance in body units: larger = flatter


# ---- 2D leg maths (side view) -----------------------------------------------
def _rotate(v: Point, deg: float) -> Point:
    a = math.radians(deg)
    return (v[0] * math.cos(a) - v[1] * math.sin(a), v[0] * math.sin(a) + v[1] * math.cos(a))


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
    knee_deg = knee_deg if math.isfinite(knee_deg) else 0.0
    ankle_deg = ankle_deg if math.isfinite(ankle_deg) else 0.0
    d_thigh = (1.0, 0.0) if sitting else (0.0, 1.0)
    knee = (hip[0] + thigh * d_thigh[0], hip[1] + thigh * d_thigh[1])
    d_shank = _rotate(d_thigh, knee_deg)
    ankle = (knee[0] + shank * d_shank[0], knee[1] + shank * d_shank[1])
    d_foot = _rotate(d_shank, -90.0 - ankle_deg)
    toe = (ankle[0] + foot * d_foot[0], ankle[1] + foot * d_foot[1])
    return {"hip": hip, "knee": knee, "ankle": ankle, "toe": toe}


def distance_to_segment(p: Point, a: Point, b: Point) -> float:
    """Shortest distance from point ``p`` to the segment ``a``-``b``."""
    abx, aby = b[0] - a[0], b[1] - a[1]
    length_sq = abx * abx + aby * aby
    if length_sq == 0.0:
        return math.hypot(p[0] - a[0], p[1] - a[1])
    t = ((p[0] - a[0]) * abx + (p[1] - a[1]) * aby) / length_sq
    t = min(1.0, max(0.0, t))
    return math.hypot(p[0] - (a[0] + t * abx), p[1] - (a[1] + t * aby))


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
        self.yaw_deg = DEFAULT_YAW_DEG
        self.pitch_deg = DEFAULT_PITCH_DEG
        self.zoom = 1.0
        self.scale = 100.0
        self.center: Point = (0.0, 0.0)
        self.pivot: Vec3 = (0.0, 0.0, 0.0)

    def reset_view(self) -> None:
        self.yaw_deg = DEFAULT_YAW_DEG
        self.pitch_deg = DEFAULT_PITCH_DEG
        self.zoom = 1.0

    def orbit(self, dx_px: float, dy_px: float, deg_per_px: float = 0.5) -> None:
        """Drag right = turn the figure to the right, drag down = look from higher up."""
        self.yaw_deg = (self.yaw_deg + dx_px * deg_per_px + 180.0) % 360.0 - 180.0
        self.pitch_deg = min(MAX_PITCH_DEG, max(MIN_PITCH_DEG,
                                                self.pitch_deg + dy_px * deg_per_px))

    def zoom_by(self, factor: float) -> None:
        self.zoom = min(MAX_ZOOM, max(MIN_ZOOM, self.zoom * factor))

    def rotate(self, v: Vec3) -> Vec3:
        """World vector -> camera axes (yaw around the vertical axis, then pitch)."""
        x, y, z = v
        yaw, pitch = math.radians(self.yaw_deg), math.radians(self.pitch_deg)
        x, z = x * math.cos(yaw) + z * math.sin(yaw), -x * math.sin(yaw) + z * math.cos(yaw)
        y, z = (y * math.cos(pitch) + z * math.sin(pitch),
                -y * math.sin(pitch) + z * math.cos(pitch))
        return (x, y, z)

    def project(self, p: Vec3) -> Projected:
        x, y, z = self.rotate((p[0] - self.pivot[0], p[1] - self.pivot[1], p[2] - self.pivot[2]))
        depth = -z  # the viewer is on the +z side, so smaller z is farther away
        factor = PERSPECTIVE_DISTANCE / max(0.2, PERSPECTIVE_DISTANCE + depth)
        pixels = self.scale * self.zoom * factor
        return Projected(self.center[0] + x * pixels, self.center[1] + y * pixels, depth, factor)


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


def vsub(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def vscale(a: Vec3, k: float) -> Vec3:
    return (a[0] * k, a[1] * k, a[2] * k)


def vdot(a: Vec3, b: Vec3) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def vunit(a: Vec3, fallback: Vec3 = (0.0, 1.0, 0.0)) -> Vec3:
    """``a`` scaled to length 1; ``fallback`` if it is (almost) zero or not finite."""
    n = math.sqrt(vdot(a, a))
    if not math.isfinite(n) or n < 1e-9:
        return fallback
    return (a[0] / n, a[1] / n, a[2] / n)


# ---- a pose: directions only, so any source can drive the same figure -----------------
UPPER_ARM, FOREARM = 0.46, 0.38  # segment lengths in body units
REST_UPPER_ARM = vunit((0.05, 0.46, 0.0))
REST_FOREARM = vunit((0.16, 0.34, 0.0))
REST_NOSE = vunit((HEAD_RADIUS - 0.01, 0.03, 0.0))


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


def encoder_pose(enc_left: float, enc_right: float, sitting: bool = False,
                 cam_side: str = "", cam_ankle: float = math.nan) -> Pose:
    """The upright figure whose knees are bent by the two encoder angles."""
    thigh, shank, foot = {}, {}, {}
    for role, knee in (("left", enc_left), ("right", enc_right)):
        ankle = cam_ankle if role == cam_side else 0.0
        pts = leg_points_3d(0.0, knee, ankle, sitting)
        thigh[role] = vunit(vsub(pts["knee"], pts["hip"]))
        shank[role] = vunit(vsub(pts["ankle"], pts["knee"]))
        foot[role] = vunit(vsub(pts["toe"], pts["ankle"]))
    both = {"left": REST_UPPER_ARM, "right": REST_UPPER_ARM}
    return Pose(up=(0.0, -1.0, 0.0), lateral=(0.0, 0.0, 1.0), thigh=thigh, shank=shank,
                foot=foot, upper_arm=both, forearm={"left": REST_FOREARM, "right": REST_FOREARM},
                nose=REST_NOSE)


def pose_joints(pose: Pose) -> Dict[str, Vec3]:
    """
    Joint positions of a pose with the hip centre at the origin.

    Keys: ``top`` (middle of the shoulders), ``head``, ``nose`` and, for each side,
    ``<side>_shoulder`` / ``_elbow`` / ``_hand`` / ``_hip`` / ``_knee`` / ``_ankle`` / ``_toe``.
    """
    top = vscale(pose.up, TORSO)
    head = vadd(top, vscale(pose.up, HEAD_RISE))
    joints: Dict[str, Vec3] = {
        "top": top, "head": head,
        "nose": vadd(head, vscale(pose.nose, HEAD_RADIUS - 0.005)),
    }
    for role, sign in (("right", -1.0), ("left", 1.0)):
        shoulder = vadd(top, vscale(pose.lateral, sign * SHOULDER_HALF_WIDTH))
        elbow = vadd(shoulder, vscale(pose.upper_arm[role], UPPER_ARM))
        hip = vscale(pose.lateral, sign * HIP_HALF_WIDTH)
        knee = vadd(hip, vscale(pose.thigh[role], THIGH))
        ankle = vadd(knee, vscale(pose.shank[role], SHANK))
        joints.update({
            f"{role}_shoulder": shoulder, f"{role}_elbow": elbow,
            f"{role}_hand": vadd(elbow, vscale(pose.forearm[role], FOREARM)),
            f"{role}_hip": hip, f"{role}_knee": knee, f"{role}_ankle": ankle,
            f"{role}_toe": vadd(ankle, vscale(pose.foot[role], FOOT)),
        })
    return joints


def knee_flexion_deg(pose: Pose, role: str) -> float:
    """Knee flexion of one leg of a pose: the angle between thigh and shank directions."""
    c = max(-1.0, min(1.0, vdot(pose.thigh[role], pose.shank[role])))
    return math.degrees(math.acos(c))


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


def _foot_bottom(pose: Pose) -> float:
    """World y (downwards) of the lowest point of the two feet: ankle or toe."""
    j = pose_joints(pose)
    return max(j[f"{role}_{point}"][1] for role in ("left", "right")
               for point in ("ankle", "toe"))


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
    return _foot_bottom(encoder_pose(0.0, 0.0)) - _foot_bottom(pose)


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
    def error(angle: float) -> float:
        x, y = leg_points((0.0, 0.0), THIGH, SHANK, FOOT, angle, 0.0, sitting)["ankle"]
        p = camera.project((x, y, z))
        return math.hypot(p.x - target[0], p.y - target[1])

    best = min((float(a) for a in range(int(MAX_DRAG_KNEE_DEG) + 1)), key=error)
    lo, hi = max(0.0, best - 1.0), min(MAX_DRAG_KNEE_DEG, best + 1.0)
    fine = [lo + i * 0.05 for i in range(int(round((hi - lo) / 0.05)) + 1)]
    return min(fine, key=error)
