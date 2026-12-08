"""
Stick Figure Widget — 2D Side-View Leg Animation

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


MAX_DRAG_KNEE_DEG = 140.0  # a dragged knee cannot be bent further than this
GRAB_RADIUS_PX = 14.0  # how close a click must be to the leg to grab it


def knee_angle_from_point(hip: Point, thigh: float, point: Point, sitting: bool = False) -> float:
    """
    Knee flexion that makes the shank point at ``point`` (inverse of leg_points).

    The result is limited to 0 .. MAX_DRAG_KNEE_DEG. A point in front of the knee
    (hyperextension) gives a straight leg; a point high above the knee gives the
    maximum bend, so the angle does not jump while the pointer swings around.
    """
    d = (1.0, 0.0) if sitting else (0.0, 1.0)
    knee = (hip[0] + thigh * d[0], hip[1] + thigh * d[1])
    v = (point[0] - knee[0], point[1] - knee[1])
    cross = d[0] * v[1] - d[1] * v[0]
    dot = d[0] * v[0] + d[1] * v[1]
    angle = math.degrees(math.atan2(cross, dot))
    if angle < -110.0:  # above the knee: nearer to fully bent than to straight
        return MAX_DRAG_KNEE_DEG
    return min(MAX_DRAG_KNEE_DEG, max(0.0, angle))


def distance_to_segment(p: Point, a: Point, b: Point) -> float:
    """Shortest distance from point ``p`` to the segment ``a``-``b``."""
    abx, aby = b[0] - a[0], b[1] - a[1]
    length_sq = abx * abx + aby * aby
    if length_sq == 0.0:
        return math.hypot(p[0] - a[0], p[1] - a[1])
    t = ((p[0] - a[0]) * abx + (p[1] - a[1]) * aby) / length_sq
    t = min(1.0, max(0.0, t))
    return math.hypot(p[0] - (a[0] + t * abx), p[1] - (a[1] + t * aby))


try:  # the widget needs Qt; the geometry above does not
    from PyQt6.QtCore import QPointF, Qt, pyqtSignal
    from PyQt6.QtGui import QColor, QFont, QPainter, QPen
    from PyQt6.QtWidgets import QWidget
except ImportError:  # pragma: no cover
    QWidget = object  # type: ignore

    def pyqtSignal(*_args):  # type: ignore  # noqa: N802
        return None


class StickFigure2DWidget(QWidget):  # type: ignore[misc]
    """
    Side-view stick figure driven by encoder and camera angles.

    With the built-in simulator connected, the near (left) leg can be dragged with
    the mouse: ``knee_dragged`` carries the requested knee angle, and a double
    click emits ``auto_requested`` to return to the automatic squat motion.
    """

    knee_dragged = pyqtSignal(float)
    auto_requested = pyqtSignal()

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
        self._drag_enabled = False
        self._dragging = False

    def set_drag_enabled(self, enabled: bool) -> None:
        """Turns mouse control of the leg on or off (simulator only)."""
        self._drag_enabled = enabled
        self._dragging = False
        if enabled:
            self.setCursor(Qt.CursorShape.PointingHandCursor)
        else:
            self.unsetCursor()
        self.update()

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

    def _layout(self) -> Tuple[float, float, float, float, float, float, float]:
        """Scale and positions shared by painting and mouse picking."""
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
        return unit, thigh, shank, foot, torso, cx, hip_y

    # The near (left) leg is drawn 3 px to the right of the body line.
    NEAR_LEG_DX = 3.0

    def _near_leg_points(self) -> Dict[str, Point]:
        _unit, thigh, shank, foot, _torso, cx, hip_y = self._layout()
        return leg_points((cx + self.NEAR_LEG_DX, hip_y), thigh, shank, foot, self.enc_left,
                          0.0, self.sitting)

    def _near_leg_hit(self, point: Point) -> bool:
        pts = self._near_leg_points()
        seq = [pts["hip"], pts["knee"], pts["ankle"], pts["toe"]]
        return any(distance_to_segment(point, a, b) <= GRAB_RADIUS_PX
                   for a, b in zip(seq, seq[1:]))

    def _emit_drag(self, point: Point) -> None:
        _unit, thigh, _shank, _foot, _torso, cx, hip_y = self._layout()
        self.knee_dragged.emit(knee_angle_from_point(
            (cx + self.NEAR_LEG_DX, hip_y), thigh, point, self.sitting))

    def mousePressEvent(self, event) -> None:  # noqa: N802 (Qt override)
        if not self._drag_enabled or event.button() != Qt.MouseButton.LeftButton:
            super().mousePressEvent(event)
            return
        pos = event.position()
        if self._near_leg_hit((pos.x(), pos.y())):
            self._dragging = True
            self._emit_drag((pos.x(), pos.y()))

    def mouseMoveEvent(self, event) -> None:  # noqa: N802 (Qt override)
        if self._dragging:
            pos = event.position()
            self._emit_drag((pos.x(), pos.y()))

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802 (Qt override)
        self._dragging = False

    def mouseDoubleClickEvent(self, event) -> None:  # noqa: N802 (Qt override)
        if self._drag_enabled:
            self._dragging = False
            self.auto_requested.emit()

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt override)
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        h = self.height()
        unit, thigh, shank, foot, torso, cx, hip_y = self._layout()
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
                ("left", self.enc_left, self.COLOR_LEFT, self.NEAR_LEG_DX))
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
        if self._drag_enabled:
            f.setPointSize(9)
            p.setFont(f)
            p.setPen(QColor("#8a93a1"))
            p.drawText(8, h - 6, "Drag the leg to move it · double-click: auto motion")
        p.end()

    @staticmethod
    def _fmt(v: float, signed: bool = False) -> str:
        if not math.isfinite(v):
            return "—"
        return f"{v:+.1f}°" if signed else f"{v:.1f}°"
