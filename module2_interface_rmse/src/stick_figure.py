"""
Stick Figure Widget — Side-View Leg Animation

Draws a simple side-view stick figure whose knees follow the encoder angles
and whose camera-facing leg is also drawn as a dashed "camera" leg with the
MediaPipe knee and ankle angles, so the two measurements can be compared at a
glance.

Geometry (figure faces right, screen y grows downwards):
* the thigh points straight down (standing) or straight forward (sitting);
* the shank is the thigh direction rotated by the knee flexion angle towards
  the back of the body;
* the foot is perpendicular to the shank, rotated by the ankle angle
  (+ dorsiflexion lifts the toes).

The geometry functions are pure and unit-tested; the widget only paints.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
from typing import Dict, Tuple

Point = Tuple[float, float]


def _rotate(v: Point, deg: float) -> Point:
    a = math.radians(deg)
    return (v[0] * math.cos(a) - v[1] * math.sin(a), v[0] * math.sin(a) + v[1] * math.cos(a))


def leg_points(hip: Point, thigh: float, shank: float, foot: float, knee_deg: float,
               ankle_deg: float = 0.0, sitting: bool = False) -> Dict[str, Point]:
    """
    Joint positions of one leg.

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


try:  # the widget needs Qt; the geometry above does not
    from PyQt6.QtCore import QPointF, Qt
    from PyQt6.QtGui import QColor, QFont, QPainter, QPen
    from PyQt6.QtWidgets import QWidget
except ImportError:  # pragma: no cover
    QWidget = object  # type: ignore


class StickFigureWidget(QWidget):  # type: ignore[misc]
    """Side-view stick figure driven by encoder and camera angles."""

    COLOR_LEFT = "#4FC3F7"
    COLOR_RIGHT = "#FFB74D"
    COLOR_CAMERA = "#E040FB"

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setMinimumSize(260, 300)
        self.sitting = False
        self.enc_left = math.nan
        self.enc_right = math.nan
        self.cam_side = ""
        self.cam_knee = math.nan
        self.cam_ankle = math.nan

    def set_values(self, enc_left: float, enc_right: float, cam_side: str,
                   cam_knee: float, cam_ankle: float) -> None:
        self.enc_left, self.enc_right = enc_left, enc_right
        self.cam_side, self.cam_knee, self.cam_ankle = cam_side, cam_knee, cam_ankle
        self.update()

    def set_sitting(self, sitting: bool) -> None:
        self.sitting = sitting
        self.update()

    def _pen(self, color: str, width: float, dashed: bool = False) -> "QPen":
        pen = QPen(QColor(color), width)
        pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        pen.setJoinStyle(Qt.PenJoinStyle.RoundJoin)
        if dashed:
            pen.setStyle(Qt.PenStyle.DashLine)
        return pen

    def _draw_leg(self, p: "QPainter", pts: Dict[str, Point], pen: "QPen") -> None:
        p.setPen(pen)
        seq = [pts["hip"], pts["knee"], pts["ankle"], pts["toe"]]
        for a, b in zip(seq, seq[1:]):
            p.drawLine(QPointF(*a), QPointF(*b))
        p.setBrush(QColor(pen.color()))
        for key in ("knee", "ankle"):
            p.drawEllipse(QPointF(*pts[key]), 4.5, 4.5)

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt override)
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        w, h = self.width(), self.height()
        top, bottom = 56.0, 12.0  # room for the labels / margin
        avail = max(60.0, h - top - bottom)
        # figure height: head 0.44 + torso 0.95 + leg (thigh + shank) 1.75 = 3.14 units
        height_units = 2.3 if self.sitting else 3.3
        unit = min(w / 2.8, avail / height_units)
        thigh, shank, foot = 0.9 * unit, 0.85 * unit, 0.3 * unit
        torso = 0.95 * unit
        cx = w * (0.36 if self.sitting else 0.5)
        hip_y = top + (avail - height_units * unit) / 2 + 0.44 * unit + torso
        hip = (cx, hip_y)
        ink = self.palette().windowText().color()

        # ground / seat
        p.setPen(self._pen(ink.name(), 1.2, dashed=True))
        if self.sitting:
            p.drawLine(QPointF(cx - 0.4 * unit, hip_y + 8), QPointF(cx + thigh, hip_y + 8))

        # torso, head, arm
        p.setPen(self._pen(ink.name(), 3.2))
        shoulder = (cx, hip_y - torso)
        p.drawLine(QPointF(*hip), QPointF(*shoulder))
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawEllipse(QPointF(cx, shoulder[1] - 0.24 * unit), 0.2 * unit, 0.2 * unit)
        p.drawLine(QPointF(*shoulder), QPointF(cx + 0.12 * unit, shoulder[1] + 0.42 * unit))
        p.drawLine(QPointF(cx + 0.12 * unit, shoulder[1] + 0.42 * unit),
                   QPointF(cx + 0.38 * unit, shoulder[1] + 0.55 * unit))

        # legs: far leg (right) first, near leg (left) on top
        legs = (("right", self.enc_right, self.COLOR_RIGHT, -3.0),
                ("left", self.enc_left, self.COLOR_LEFT, 3.0))
        for side, knee, color, dx in legs:
            ankle = self.cam_ankle if side == self.cam_side else 0.0
            pts = leg_points((hip[0] + dx, hip[1]), thigh, shank, foot, knee, ankle, self.sitting)
            self._draw_leg(p, pts, self._pen(color, 5.0))

        if self.cam_side in ("left", "right") and math.isfinite(self.cam_knee):
            pts = leg_points(hip, thigh, shank, foot, self.cam_knee, self.cam_ankle, self.sitting)
            self._draw_leg(p, pts, self._pen(self.COLOR_CAMERA, 2.4, dashed=True))

        # labels
        f = QFont()
        f.setPointSize(10)
        p.setFont(f)
        y = 18
        for text, color in (
            (f"Encoder L  {self._fmt(self.enc_left)}", self.COLOR_LEFT),
            (f"Encoder R  {self._fmt(self.enc_right)}", self.COLOR_RIGHT),
            (f"Camera {self.cam_side or '-'}  knee {self._fmt(self.cam_knee)}"
             f"  ankle {self._fmt(self.cam_ankle, signed=True)}", self.COLOR_CAMERA),
        ):
            p.setPen(QColor(color))
            p.drawText(8, y, text)
            y += 16
        p.end()

    @staticmethod
    def _fmt(v: float, signed: bool = False) -> str:
        if not math.isfinite(v):
            return "—"
        return f"{v:+.1f}°" if signed else f"{v:.1f}°"
