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

Pure Python (no Qt, no OpenCV), unit-tested with fake landmarks.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import dataclasses
import math
import time
from typing import Dict, List, Optional, Sequence, Tuple

from .figure3d import (
    HEAD_RADIUS,
    Pose,
    Vec3,
    encoder_pose,
    pose_joints,
    vadd,
    vdot,
    vscale,
    vsub,
    vunit,
)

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

MIN_VISIBILITY = 0.4  # a landmark below this is not trusted
# A leg is only followed when its hip, knee and ankle are all inside the frame and seen
# at least this well. Just below this a part of the body is hidden (a squatting person's
# hips behind the knees): the leg then keeps its last direction.
LEG_MIN_VISIBILITY = 0.4
# A joint whose position lies outside the frame by more than this (a fraction of the
# frame size) is out of the picture: the detector can only guess where it is.
FRAME_MARGIN = 0.02
LEG_HOLD_S = 1.0  # a leg that is out of the frame keeps its last direction this long ...
EASE_RATE = 4.6  # exp(-4.6) = 1 %: the leg is 99 % back after LEG_EASE_S
LEG_EASE_S = 1.0  # ... then is 99 % of the way back to standing straight after this long
DEPTH_GAIN = 0.5  # < 1 flattens the noisy depth estimate of a single camera
DEFAULT_SMOOTHING = 0.5  # weight of the newest frame: 1 = no smoothing


# ---- landmarks -> pose ------------------------------------------------------------
def _leg_indices(role: str) -> Tuple[int, int, int]:
    return (L_HIP, L_KNEE, L_ANKLE) if role == "left" else (R_HIP, R_KNEE, R_ANKLE)


def leg_out_of_frame(landmarks: Optional[Sequence[Landmark]], role: str) -> bool:
    """True if the hip, knee or ankle of this leg lies outside the camera frame."""
    if landmarks is None or len(landmarks) < LANDMARK_COUNT:
        return False
    lo, hi = -FRAME_MARGIN, 1.0 + FRAME_MARGIN
    return any(not (lo <= landmarks[i][0] <= hi and lo <= landmarks[i][1] <= hi)
               for i in _leg_indices(role))


def leg_is_seen(landmarks: Optional[Sequence[Landmark]], role: str) -> bool:
    """True if this leg ("left" / "right") is in the frame and its joints are seen."""
    if landmarks is None or len(landmarks) < LANDMARK_COUNT or leg_out_of_frame(landmarks, role):
        return False
    return all(landmarks[i][3] >= LEG_MIN_VISIBILITY for i in _leg_indices(role))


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
    if landmarks is None or len(landmarks) < LANDMARK_COUNT:
        return None
    base = previous if previous is not None else encoder_pose(0.0, 0.0)
    pts: List[Vec3] = [(lm[0] * aspect, lm[1], -lm[2] * aspect * depth_gain) for lm in landmarks]
    vis = [lm[3] for lm in landmarks]

    def seen(*idx: int) -> bool:
        return all(vis[i] >= MIN_VISIBILITY for i in idx)

    leg_seen = {role: leg_is_seen(landmarks, role) for role in ("left", "right")}

    def direction(i: int, j: int, fallback: Vec3) -> Vec3:
        return vunit(vsub(pts[j], pts[i]), fallback) if seen(i, j) else fallback

    def in_frame(k: int) -> bool:
        lo, hi = -FRAME_MARGIN, 1.0 + FRAME_MARGIN
        return lo <= landmarks[k][0] <= hi and lo <= landmarks[k][1] <= hi

    def centre(i: int, j: int, inside: bool = False) -> Optional[Vec3]:
        found = [pts[k] for k in (i, j) if seen(k) and (in_frame(k) or not inside)]
        if not found:
            return None
        return vscale(vadd(found[0], found[-1]), 0.5)

    up = base.up
    # A hip or shoulder outside the frame is only a guess of the detector (a person leaning
    # into the camera: the hips are below the picture). The trunk then keeps its last
    # direction instead of snapping upright.
    hips = centre(L_HIP, R_HIP, inside=True)
    shoulders = centre(L_SHOULDER, R_SHOULDER, inside=True)
    if hips is not None and shoulders is not None:
        up = vunit(vsub(shoulders, hips), base.up)

    across = (0.0, 0.0, 0.0)  # right side -> left side
    for left, right in ((L_SHOULDER, R_SHOULDER), (L_HIP, R_HIP)):
        if seen(left, right) and in_frame(left) and in_frame(right):
            across = vadd(across, vsub(pts[left], pts[right]))
    across = vsub(across, vscale(up, vdot(across, up)))  # square to the spine
    lateral = vunit(across, base.lateral)

    ears = centre(L_EAR, R_EAR)
    nose = base.nose
    if ears is not None and seen(NOSE):
        nose = vunit(vsub(pts[NOSE], ears), base.nose)

    sides = {"left": (L_SHOULDER, L_ELBOW, L_WRIST, L_HIP, L_KNEE, L_ANKLE, L_FOOT_INDEX),
             "right": (R_SHOULDER, R_ELBOW, R_WRIST, R_HIP, R_KNEE, R_ANKLE, R_FOOT_INDEX)}
    out: Dict[str, Dict[str, Vec3]] = {k: {} for k in
                                       ("thigh", "shank", "foot", "upper_arm", "forearm")}
    for role, (sh, el, wr, hip, kn, an, ft) in sides.items():
        out["upper_arm"][role] = direction(sh, el, base.upper_arm[role])
        out["forearm"][role] = direction(el, wr, base.forearm[role])
        tracked = leg_seen[role]  # a guessed leg keeps its previous direction
        out["thigh"][role] = direction(hip, kn, base.thigh[role]) if tracked \
            else base.thigh[role]
        out["shank"][role] = direction(kn, an, base.shank[role]) if tracked \
            else base.shank[role]
        out["foot"][role] = direction(an, ft, base.foot[role]) if tracked \
            else base.foot[role]
    return Pose(up=up, lateral=lateral, nose=nose, thigh=out["thigh"], shank=out["shank"],
                foot=out["foot"], upper_arm=out["upper_arm"], forearm=out["forearm"])


# ---- smoothing --------------------------------------------------------------------
def _blend(old: Vec3, new: Vec3, weight: float) -> Vec3:
    return vunit(vadd(vscale(old, 1.0 - weight), vscale(new, weight)), new)


def blend_poses(old: Pose, new: Pose, weight: float) -> Pose:
    """Directions moved ``weight`` (0..1) of the way from ``old`` to ``new``."""
    def each(a: Dict[str, Vec3], b: Dict[str, Vec3]) -> Dict[str, Vec3]:
        return {k: _blend(a[k], b[k], weight) for k in b}

    return Pose(up=_blend(old.up, new.up, weight), lateral=_blend(old.lateral, new.lateral, weight),
                nose=_blend(old.nose, new.nose, weight), thigh=each(old.thigh, new.thigh),
                shank=each(old.shank, new.shank), foot=each(old.foot, new.foot),
                upper_arm=each(old.upper_arm, new.upper_arm),
                forearm=each(old.forearm, new.forearm))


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
        self.smoothing = smoothing
        self.depth_gain = depth_gain
        self._pose: Optional[Pose] = None
        self._lost_since: Dict[str, Optional[float]] = {"left": None, "right": None}
        self._last_time: Optional[float] = None

    def reset(self) -> None:
        self._pose = None
        self._lost_since = {"left": None, "right": None}
        self._last_time = None

    def update(self, landmarks: Optional[Sequence[Landmark]], aspect: float,
               now: Optional[float] = None) -> Optional[Pose]:
        """The smoothed pose, or None if this frame has no landmarks."""
        raw = pose_from_landmarks(landmarks, aspect, self._pose, self.depth_gain)
        if raw is None:
            return None
        now = time.monotonic() if now is None else now
        self._pose = raw if self._pose is None else blend_poses(self._pose, raw, self.smoothing)
        self._ease_unseen_legs(landmarks, now)
        self._last_time = now
        return self._pose

    def _ease_unseen_legs(self, landmarks: Sequence[Landmark], now: float) -> None:
        dt = 0.0 if self._last_time is None else max(0.0, now - self._last_time)
        standing = encoder_pose(0.0, 0.0)
        pose = self._pose
        changes: Dict[str, Dict[str, Vec3]] = {}
        for role in ("left", "right"):
            if not leg_out_of_frame(landmarks, role):
                self._lost_since[role] = None  # seen, or only hidden: nothing to ease
                continue
            if self._lost_since[role] is None:
                self._lost_since[role] = now
            if now - self._lost_since[role] < LEG_HOLD_S:
                continue
            weight = 1.0 if LEG_EASE_S <= 0 else 1.0 - math.exp(-EASE_RATE * dt / LEG_EASE_S)
            for part in ("thigh", "shank", "foot"):
                current = changes.get(part, dict(getattr(pose, part)))
                current[role] = _blend(current[role], getattr(standing, part)[role], weight)
                changes[part] = current
        if changes:
            self._pose = dataclasses.replace(pose, **changes)


# ---- fake landmarks for trying the app without a camera -----------------------------------
SYNTHETIC_SCALE = 0.2  # frame heights per body unit: the figure fills about 60 % of the frame


def synthetic_landmarks(pose: Pose, aspect: float = 16.0 / 9.0,
                        facing: float = 1.0) -> List[Landmark]:
    """
    The 33 landmarks a camera would report for ``pose`` (the inverse of
    pose_from_landmarks), with the person in the middle of the frame.

    Used by the simulated camera and by the tests. ``facing`` = -1 mirrors the
    person so that they look to the left of the image.
    """
    joints = pose_joints(pose)
    head = joints["head"]
    ears = {L_EAR: vadd(head, vscale(pose.lateral, HEAD_RADIUS)),
            R_EAR: vadd(head, vscale(pose.lateral, -HEAD_RADIUS))}
    named: Dict[int, Vec3] = {NOSE: joints["nose"], **ears}
    for side, offset in (("left", 0), ("right", 1)):
        for idx, key in ((L_SHOULDER, "shoulder"), (L_ELBOW, "elbow"), (L_WRIST, "hand"),
                         (L_HIP, "hip"), (L_KNEE, "knee"), (L_ANKLE, "ankle"),
                         (L_FOOT_INDEX, "toe")):
            named[idx + offset] = joints[f"{side}_{key}"]
    landmarks: List[Landmark] = [(0.5, 0.5, 0.0, 0.0)] * LANDMARK_COUNT
    mid_y = joints["top"][1] / 2.0  # keep the body in the middle of the frame vertically
    for idx, (x, y, z) in named.items():
        landmarks[idx] = (0.5 + facing * x * SYNTHETIC_SCALE / aspect,
                          0.5 + (y - mid_y) * SYNTHETIC_SCALE,
                          -z * SYNTHETIC_SCALE / aspect, 0.95)
    return landmarks
