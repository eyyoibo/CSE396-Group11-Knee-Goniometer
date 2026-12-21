"""
Side Panel — Leg-Shaped Angle Gauge, 10 s Plot and Session Range

Drawn to the right of the video in the Module 3 window. It shows the
filtered knee angle as a schematic leg whose shank turns by the measured
angle, the last 10 seconds as a plot, and the session Min / Max / ROM.

Only OpenCV drawing primitives (lines, polygons, circles, text) are used;
the leg geometry and the plot scaling are computed here.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
from collections import deque
from typing import Deque, Dict, Optional, Tuple

import cv2
import numpy as np

Point = Tuple[float, float]

MAX_ANGLE = 150.0  # range of the plot (deg)
BASE_W, BASE_H = 360, 720  # the panel is drawn at this size, then scaled

BG = (30, 30, 30)
TEXT = (235, 235, 235)
DIM = (140, 140, 140)
LEG = (190, 170, 120)
LEG_INVALID = (100, 100, 100)
JOINT = (0, 165, 255)
ARC = (255, 255, 0)
GHOST = (90, 90, 90)
PLOT = (0, 255, 128)
FONT = cv2.FONT_HERSHEY_SIMPLEX

# Empty panel, copied for each render: np.full with a colour tuple took
# 1.6 ms per frame, a copy 0.05 ms (issue #76).
_BACKGROUND = np.full((BASE_H, BASE_W, 3), BG, dtype=np.uint8)


class PanelState:
    """
    Values shown on the panel. Pure Python, so it is unit-tested without a window.

    ``angle`` is NaN for frames without a valid pose. Min / Max / ROM cover
    the valid angles since the start or the last :meth:`reset_range`; the
    plot and the valid-frame ratio cover the last ``history_s`` seconds.

    When the measured leg changes (``side`` left <-> right), Min / Max are
    reset and the plot line is broken, so the two knees are never mixed.
    Frames without a person (``side`` "") do not count as a change.
    """

    def __init__(self, history_s: float = 10.0) -> None:
        self.history_s = history_s
        self.history: Deque[Tuple[float, float, str]] = deque()  # (time_s, angle_deg, leg)
        self.angle = self.ankle = float("nan")
        # Whole-degree numbers on screen (landmark_filter.SteadyReadout); the
        # plot, gauge and Min / Max use the unrounded angle.
        self.shown = self.ankle_shown = float("nan")
        self.last_valid_angle = 0.0
        self.side = ""
        self.leg = ""  # last measured leg, kept through frames without a person
        self.visibility = self.fps = 0.0
        self.frame_idx = 0
        self.direction = 1  # +1: shank drawn to the right, -1: to the left
        self.reset_range()

    def reset_range(self) -> None:
        """Clears the session Min / Max (the 'c' key)."""
        self.min_angle = self.max_angle = float("nan")

    def update(self, t: float, angle: float, ankle: float = float("nan"), side: str = "",
               visibility: float = 0.0, fps: float = 0.0, frame_idx: int = 0,
               direction: Optional[int] = None, shown: Optional[float] = None,
               ankle_shown: Optional[float] = None) -> None:
        """
        Adds one frame. ``direction`` None keeps the previous drawing side;
        ``shown`` / ``ankle_shown`` are the numbers to print (default: the
        angles rounded to whole degrees).
        """
        self.angle, self.ankle, self.side = angle, ankle, side
        self.shown = float(round(angle)) if shown is None and math.isfinite(angle) else (
            float("nan") if shown is None else shown)
        self.ankle_shown = float(round(ankle)) if ankle_shown is None and math.isfinite(
            ankle) else (float("nan") if ankle_shown is None else ankle_shown)
        self.visibility, self.fps, self.frame_idx = visibility, fps, frame_idx
        if direction:
            self.direction = direction
        if side and side != self.leg:
            if self.leg:  # the other knee is measured now: start its own range
                self.reset_range()
            self.leg = side
        self.history.append((t, angle, self.leg))
        while self.history[0][0] < t - self.history_s:
            self.history.popleft()
        if math.isfinite(angle):
            self.last_valid_angle = angle
            self.min_angle = float(np.fmin(self.min_angle, angle))  # fmin ignores NaN
            self.max_angle = float(np.fmax(self.max_angle, angle))

    @property
    def rom(self) -> float:
        """Range of motion, Max - Min (NaN before the first valid frame)."""
        return self.max_angle - self.min_angle

    @property
    def valid_ratio(self) -> float:
        """Share of frames with a valid angle in the history window."""
        if not self.history:
            return 0.0
        return sum(math.isfinite(a) for _, a, _ in self.history) / len(self.history)


def leg_direction(pixels: Dict[str, Point]) -> Optional[int]:
    """
    Which way the shank bends in the video, so the panel leg matches it.

    Sign of the 2D cross product of thigh (knee -> hip) and shank
    (knee -> ankle) in image coordinates: +1 means the shank is drawn to the
    right when the thigh points up. None when the leg is almost straight
    (|sin| < 0.05, about 3 deg), where the side cannot be told.
    """
    (hx, hy), (kx, ky), (ax, ay) = pixels["hip"], pixels["knee"], pixels["ankle"]
    ux, uy, vx, vy = hx - kx, hy - ky, ax - kx, ay - ky
    cross = ux * vy - uy * vx
    if abs(cross) <= 0.05 * math.hypot(ux, uy) * math.hypot(vx, vy):
        return None
    return 1 if cross > 0 else -1


def leg_points(angle_deg: float, knee: Point, thigh_len: float, shank_len: float,
               direction: int = 1) -> Dict[str, Point]:
    """
    Joint positions of the schematic leg (image coordinates, y down).

    The thigh points straight up from the knee. The shank starts straight
    down (0 deg = full extension) and turns by ``angle_deg`` towards
    ``direction``: 90 deg is horizontal. The foot is perpendicular to the
    shank and points away from the bending side.
    """
    a = math.radians(angle_deg)
    sx, sy = direction * math.sin(a), math.cos(a)  # unit vector along the shank
    kx, ky = knee
    ankle = (kx + shank_len * sx, ky + shank_len * sy)
    foot_len = 0.3 * shank_len
    return {
        "hip": (kx, ky - thigh_len),
        "knee": knee,
        "ankle": ankle,
        "toe": (ankle[0] - direction * foot_len * sy, ankle[1] + direction * foot_len * sx),
    }


def _ipt(p: Point) -> Tuple[int, int]:
    return int(round(p[0])), int(round(p[1]))


def _text(img: np.ndarray, s: str, org: Point, scale: float = 0.5,
          color: Tuple[int, int, int] = TEXT, thickness: int = 1) -> None:
    cv2.putText(img, s, _ipt(org), FONT, scale, color, thickness, cv2.LINE_AA)


def _limb(img: np.ndarray, p0: Point, p1: Point, w0: float, w1: float,
          color: Tuple[int, int, int]) -> None:
    """Tapered segment: a quadrilateral, ``w0`` / ``w1`` half-widths at the ends."""
    dx, dy = p1[0] - p0[0], p1[1] - p0[1]
    length = math.hypot(dx, dy) or 1.0
    nx, ny = -dy / length, dx / length  # unit normal
    quad = [(p0[0] + nx * w0, p0[1] + ny * w0), (p1[0] + nx * w1, p1[1] + ny * w1),
            (p1[0] - nx * w1, p1[1] - ny * w1), (p0[0] - nx * w0, p0[1] - ny * w0)]
    cv2.fillPoly(img, [np.array([_ipt(q) for q in quad], dtype=np.int32)], color, cv2.LINE_AA)


def _fmt(value: float, fmt: str = "{:.1f}") -> str:
    return fmt.format(value) if math.isfinite(value) else "--"


def _draw_gauge(img: np.ndarray, state: PanelState, knee: Point) -> None:
    thigh, shank, d = 95.0, 105.0, state.direction
    valid = math.isfinite(state.angle)
    angle = min(max(state.angle if valid else state.last_valid_angle, 0.0), 180.0)

    for ghost in (state.min_angle, state.max_angle):  # session range
        if math.isfinite(ghost):
            ghost_ankle = leg_points(ghost, knee, thigh, shank, d)["ankle"]
            cv2.line(img, _ipt(knee), _ipt(ghost_ankle), GHOST, 2, cv2.LINE_AA)

    p = leg_points(angle, knee, thigh, shank, d)
    color = LEG if valid else LEG_INVALID
    _limb(img, p["hip"], knee, 17, 13, color)
    _limb(img, knee, p["ankle"], 12, 7, color)
    _limb(img, p["ankle"], p["toe"], 7, 4, color)
    if valid and angle > 0:
        # OpenCV measures arc angles clockwise from +x; straight down is 90.
        cv2.ellipse(img, _ipt(knee), (40, 40), 0, 90, 90 - d * angle, ARC, 2, cv2.LINE_AA)
    cv2.circle(img, _ipt(knee), 11, JOINT if valid else LEG_INVALID, -1, cv2.LINE_AA)


def _draw_plot(img: np.ndarray, state: PanelState, x0: int, y0: int, x1: int, y1: int) -> None:
    cv2.rectangle(img, (x0, y0), (x1, y1), DIM, 1)
    for a in range(0, int(MAX_ANGLE) + 1, 30):
        y = int(round(y1 - a / MAX_ANGLE * (y1 - y0)))
        cv2.line(img, (x0, y), (x1, y), (60, 60, 60), 1)
        _text(img, str(a), (x0 - 32, y + 4), 0.38, DIM)
    if not state.history:
        return
    t_end = state.history[-1][0]
    segment: list = []
    segments = [segment]
    previous_leg = state.history[0][2]
    for t, a, leg in state.history:  # NaN frames and leg changes break the line
        if not math.isfinite(a) or leg != previous_leg:
            segment = []
            segments.append(segment)
            previous_leg = leg
        if not math.isfinite(a):
            continue
        x = x1 - (t_end - t) / state.history_s * (x1 - x0)
        y = y1 - min(max(a, 0.0), MAX_ANGLE) / MAX_ANGLE * (y1 - y0)
        segment.append(_ipt((x, y)))
    cv2.polylines(img, [np.array(s, dtype=np.int32) for s in segments if len(s) > 1],
                  False, PLOT, 2, cv2.LINE_AA)


def render_panel(state: PanelState, height: int) -> np.ndarray:
    """
    Draws the panel. It is laid out at 360 x 720 and scaled to ``height``
    so it can be stacked next to a video frame of that height.

    Returns:
        BGR ``uint8`` image of shape (height, round(360 * height / 720), 3).
    """
    img = _BACKGROUND.copy()
    side = f"{state.side.capitalize()} leg" if state.side else "No leg"
    _text(img, "KNEE ANGLE", (20, 35), 0.7, TEXT, 2)
    _text(img, side, (240, 35), 0.55, DIM)
    _text(img, _fmt(state.shown, "{:.0f}") + " deg", (20, 100), 1.5, TEXT, 3)
    if not math.isfinite(state.angle):
        _text(img, "No valid pose", (200, 95), 0.6, (80, 80, 230), 2)

    _draw_gauge(img, state, (180.0, 265.0))

    _text(img, f"Min {_fmt(state.min_angle, '{:.0f}')}   Max {_fmt(state.max_angle, '{:.0f}')}"
               f"   ROM {_fmt(state.rom, '{:.0f}')}", (20, 455), 0.55)
    _text(img, f"Ankle {_fmt(state.ankle_shown, '{:+.0f}')} deg", (20, 482), 0.55)
    _text(img, f"Last {state.history_s:.0f} s", (20, 512), 0.45, DIM)
    _draw_plot(img, state, 45, 522, 345, 652)
    _text(img, f"FPS {state.fps:.1f}  valid {state.valid_ratio:.0%}  "
               f"vis {state.visibility:.2f}  #{state.frame_idx}", (20, 682), 0.45)
    _text(img, "c: reset min/max    q / ESC: quit", (20, 708), 0.45, DIM)

    if height == BASE_H:
        return img
    return cv2.resize(img, (int(round(BASE_W * height / BASE_H)), height),
                      interpolation=cv2.INTER_AREA)
