"""
Stick Figure Widget — 3D Leg Animation

Draws a 3D figure with two sources:

* encoders (default): the knees follow the encoder angles, and the camera leg
  (MediaPipe knee and ankle) is a thin dashed leg next to the matching encoder
  leg, so the two measurements can be compared at a glance;
* camera pose: from the first detected person until the camera is stopped, the whole
  figure copies the person in front of the camera (both legs, torso, arms, head). If
  the person leaves the picture the figure holds its last pose and the label says so,
  instead of jumping back to the encoder figure.

The view can be turned with the mouse (drag = rotate, wheel = zoom). The maths
(3D model, orbit camera, perspective, dragging a leg) lives in ``figure3d.py`` and
is unit-tested; this widget only paints and forwards mouse events.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
import time
from typing import List, Optional, Sequence, Tuple, Union

from .figure3d import (
    Ball,
    Bone,
    Camera3D,
    body_height,
    distance_to_segment,
    figure_parts,
    figure_pivot,
    floor_lines,
    grounded_pose_parts,
    knee_angle_from_screen,
    shadow_bones,
    HIP_HALF_WIDTH,
)
from .pose_retarget import Landmark, PoseTracker

GRAB_RADIUS_PX = 14.0  # how close a click must be to the leg to grab it
POSE_STALE_S = 0.5  # without a new camera pose for this long, the person counts as lost

try:  # the widget needs Qt; the geometry in figure3d.py does not
    from PyQt6.QtCore import QPointF, QRectF, Qt, pyqtSignal
    from PyQt6.QtGui import (QBrush, QColor, QFont, QLinearGradient, QPainter, QPen, QPolygonF,
                             QRadialGradient)
    from PyQt6.QtWidgets import QWidget
except ImportError:  # pragma: no cover
    QWidget = object  # type: ignore

    def pyqtSignal(*_args):  # type: ignore  # noqa: N802
        return None


class StickFigureWidget(QWidget):  # type: ignore[misc]
    """
    3D stick figure driven by encoder and camera angles.

    Mouse: dragging empty space (or with the right button anywhere) rotates the
    view, the wheel zooms, a right double-click resets the view. With the built-in
    simulator connected, the near (left) leg can also be dragged: ``knee_dragged``
    carries the requested knee angle, and a double click emits ``auto_requested``
    to return to the automatic squat motion.
    """

    knee_dragged = pyqtSignal(float)
    auto_requested = pyqtSignal()

    COLOR_LEFT = "#4FC3F7"
    COLOR_RIGHT = "#FFB74D"
    COLOR_CAMERA = "#E040FB"
    # clothes and skin: mid tones, so the shading shows on light and dark themes
    COLOR_SKIN = "#E3B791"
    COLOR_SHIRT = "#62708A"
    COLOR_PANTS = "#465266"
    COLOR_SHOE = "#2B3340"
    LIGHT = (-0.6, -0.8)  # the light comes from the upper left of the screen

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setMinimumSize(260, 300)
        self.setMouseTracking(True)
        self.setCursor(Qt.CursorShape.OpenHandCursor)
        self.sitting = False
        self.enc_left = math.nan
        self.enc_right = math.nan
        self.cam_side = ""
        self.cam_knee = math.nan
        self.cam_ankle = math.nan
        self._camera = Camera3D()
        self._tracker = PoseTracker()
        self._pose = None  # latest smoothed pose from the camera landmarks
        self._pose_time = -math.inf
        self._user_rotated = False  # the user turned the view, so leave it alone
        self._drag_enabled = False
        self._dragging = False  # a leg is being dragged
        self._orbiting = False  # the view is being rotated
        self._last_pos: Tuple[float, float] = (0.0, 0.0)

    # ---- state ---------------------------------------------------------------
    def set_drag_enabled(self, enabled: bool) -> None:
        """Turns mouse control of the leg on or off (simulator only)."""
        self._drag_enabled = enabled
        self._dragging = False
        self.update()

    def set_values(self, enc_left: float, enc_right: float, cam_side: str,
                   cam_knee: float, cam_ankle: float) -> None:
        self.enc_left, self.enc_right = enc_left, enc_right
        self.cam_side, self.cam_knee, self.cam_ankle = cam_side, cam_knee, cam_ankle
        self.update()

    def set_sitting(self, sitting: bool) -> None:
        self.sitting = sitting
        self.update()

    def reset_view(self) -> None:
        self._camera.reset_view()
        self._user_rotated = False
        self.update()

    def set_camera_pose(self, landmarks: Optional[Sequence[Landmark]], aspect: float) -> None:
        """
        Feeds one camera frame: the figure copies the person while frames keep coming.

        Args:
            landmarks: the 33 ``(x, y, z, visibility)`` MediaPipe landmarks, or None if no
                person was found (the last pose is held).
            aspect: frame width / height.
        """
        pose = self._tracker.update(landmarks, aspect)
        if pose is None:
            return
        if not self._pose_active() and not self._user_rotated:
            self._camera.yaw_deg, self._camera.pitch_deg, self._camera.zoom = 0.0, 0.0, 1.0
        self._pose, self._pose_time = pose, time.monotonic()
        self.update()

    def clear_camera_pose(self) -> None:
        """The camera stopped: back to the encoder figure and the default view."""
        was_active = self._pose_active()
        self._tracker.reset()
        self._pose = None
        if was_active and not self._user_rotated:
            self._camera.reset_view()
        self.update()

    def _pose_active(self) -> bool:
        """The figure follows the camera (from the first detected person until stop)."""
        return self._pose is not None

    def _pose_fresh(self) -> bool:
        """A camera pose arrived within the last POSE_STALE_S seconds."""
        return time.monotonic() - self._pose_time < POSE_STALE_S

    def _shows_sitting(self) -> bool:
        """The seat and the sitting posture belong to the encoder figure only."""
        return self.sitting and not self._pose_active()

    # ---- shared by painting and mouse picking ---------------------------------
    def _sync_camera(self) -> Camera3D:
        """Fits the camera to the current widget size and pose."""
        w, h = self.width(), self.height()
        top, bottom = 56.0, 34.0  # room for the labels above and the hint below
        avail = max(60.0, h - top - bottom)
        cam = self._camera
        sitting = self._shows_sitting()
        cam.scale = min(w / 2.8, avail / (body_height(sitting) + 0.15))
        cam.center = (w / 2.0, top + avail / 2.0)
        cam.pivot = figure_pivot(sitting)
        return cam

    def _parts(self) -> Tuple[List[Bone], List[Ball]]:
        if self._pose_active():
            return grounded_pose_parts(self._pose)
        return figure_parts(self.enc_left, self.enc_right, self.sitting,
                            self.cam_side, self.cam_knee, self.cam_ankle)

    def _left_leg_hit(self, point: Tuple[float, float]) -> bool:
        if self._pose_active():  # the figure follows the camera, not the mouse
            return False
        cam = self._sync_camera()
        bones, _balls = self._parts()
        for b in bones:
            if b.role != "left":
                continue
            pa, pb = cam.project(b.a), cam.project(b.b)
            if distance_to_segment(point, (pa.x, pa.y), (pb.x, pb.y)) <= GRAB_RADIUS_PX:
                return True
        return False

    def _emit_drag(self, point: Tuple[float, float]) -> None:
        cam = self._sync_camera()
        self.knee_dragged.emit(knee_angle_from_screen(cam, HIP_HALF_WIDTH, point, self.sitting))

    # ---- mouse ---------------------------------------------------------------
    def mousePressEvent(self, event) -> None:  # noqa: N802 (Qt override)
        pos = event.position()
        point = (pos.x(), pos.y())
        button = event.button()
        if button == Qt.MouseButton.LeftButton and self._drag_enabled \
                and self._left_leg_hit(point):
            self._dragging = True
            self._emit_drag(point)
            return
        if button in (Qt.MouseButton.LeftButton, Qt.MouseButton.RightButton,
                      Qt.MouseButton.MiddleButton):
            self._orbiting = True
            self._user_rotated = True
            self._last_pos = point
            self.setCursor(Qt.CursorShape.ClosedHandCursor)
            return
        super().mousePressEvent(event)

    def mouseMoveEvent(self, event) -> None:  # noqa: N802 (Qt override)
        pos = event.position()
        point = (pos.x(), pos.y())
        if self._dragging:
            self._emit_drag(point)
        elif self._orbiting:
            self._camera.orbit(point[0] - self._last_pos[0], point[1] - self._last_pos[1])
            self._last_pos = point
            self.update()
        else:  # hovering: show whether the leg can be grabbed
            over_leg = self._drag_enabled and self._left_leg_hit(point)
            self.setCursor(Qt.CursorShape.PointingHandCursor if over_leg
                           else Qt.CursorShape.OpenHandCursor)

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802 (Qt override)
        self._dragging = False
        self._orbiting = False
        self.setCursor(Qt.CursorShape.OpenHandCursor)

    def mouseDoubleClickEvent(self, event) -> None:  # noqa: N802 (Qt override)
        self._dragging = False
        self._orbiting = False
        if self._drag_enabled and event.button() == Qt.MouseButton.LeftButton:
            self.auto_requested.emit()
        else:
            self.reset_view()

    def wheelEvent(self, event) -> None:  # noqa: N802 (Qt override)
        self._camera.zoom_by(1.1 ** (event.angleDelta().y() / 120.0))
        self.update()

    # ---- painting ------------------------------------------------------------
    @staticmethod
    def _pen(color: Union[str, "QColor"], width: float, dashed: bool = False) -> "QPen":
        pen = QPen(QColor(color), width)
        pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        pen.setJoinStyle(Qt.PenJoinStyle.RoundJoin)
        if dashed:
            pen.setStyle(Qt.PenStyle.DashLine)
        return pen

    def _role_color(self, role: str, ink: "QColor") -> "QColor":
        return QColor({"left": self.COLOR_LEFT, "right": self.COLOR_RIGHT,
                       "camera": self.COLOR_CAMERA, "skin": self.COLOR_SKIN,
                       "shirt": self.COLOR_SHIRT,
                       "pants": self.COLOR_PANTS}.get(role, ink.name()))

    def _draw_bone(self, p: "QPainter", cam: Camera3D, bone: Bone, ink: "QColor") -> None:
        a, b = cam.project(bone.a), cam.project(bone.b)
        ppu = cam.scale * cam.zoom  # pixels per body unit
        end_width = bone.width if bone.width_end is None else bone.width_end
        ra, rb = bone.width / 2.0 * ppu * a.scale, end_width / 2.0 * ppu * b.scale
        start, end = QPointF(a.x, a.y), QPointF(b.x, b.y)
        if bone.role == "shadow":
            p.setPen(self._pen(QColor(0, 0, 0, 45), max(1.5, ra + rb)))
            p.drawLine(start, end)
            return
        if bone.dashed:
            color = ink if bone.role == "seat" else self._role_color(bone.role, ink)
            p.setPen(self._pen(color, max(1.5, ra + rb), dashed=True))
            p.drawLine(start, end)
            return

        # A tapered round-ended tube: a trapezoid plus a circle at each end, all filled
        # with one gradient across the limb so it looks round and lit from one side.
        color = QColor(self.COLOR_SHOE) if bone.part == "foot" \
            else self._role_color(bone.role, ink)
        dx, dy = b.x - a.x, b.y - a.y
        length = math.hypot(dx, dy)
        nx, ny = (-dy / length, dx / length) if length > 0.5 else (1.0, 0.0)
        if nx * self.LIGHT[0] + ny * self.LIGHT[1] < 0.0:  # normal faces the light
            nx, ny = -nx, -ny
        rmax = max(ra, rb)
        mx, my = (a.x + b.x) / 2.0, (a.y + b.y) / 2.0
        grad = QLinearGradient(QPointF(mx + nx * rmax, my + ny * rmax),
                               QPointF(mx - nx * rmax, my - ny * rmax))
        grad.setColorAt(0.0, color.lighter(130))
        grad.setColorAt(0.35, color)
        grad.setColorAt(1.0, color.darker(160))
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QBrush(grad))
        p.drawPolygon(QPolygonF([QPointF(a.x + nx * ra, a.y + ny * ra),
                                 QPointF(b.x + nx * rb, b.y + ny * rb),
                                 QPointF(b.x - nx * rb, b.y - ny * rb),
                                 QPointF(a.x - nx * ra, a.y - ny * ra)]))
        p.drawEllipse(start, ra, ra)
        p.drawEllipse(end, rb, rb)

    def _draw_ball(self, p: "QPainter", cam: Camera3D, ball: Ball, ink: "QColor") -> None:
        c = cam.project(ball.center)
        r = ball.radius * cam.scale * cam.zoom * c.scale
        color = self._role_color(ball.role, ink)
        lx, ly = self.LIGHT
        grad = QRadialGradient(QPointF(c.x + 0.4 * r * lx, c.y + 0.4 * r * ly), r * 1.5)
        grad.setColorAt(0.0, color.lighter(135))
        grad.setColorAt(1.0, color.darker(140))
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QBrush(grad))
        p.drawEllipse(QPointF(c.x, c.y), r, r)

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt override)
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        cam = self._sync_camera()
        ink = self.palette().windowText().color()
        bones, balls = self._parts()

        # floor grid and the shadow of the figure
        p.setPen(self._pen(QColor(128, 128, 128, 70), 1.0))
        sitting = self._shows_sitting()
        for a, b in floor_lines(sitting):
            pa, pb = cam.project(a), cam.project(b)
            p.drawLine(QPointF(pa.x, pa.y), QPointF(pb.x, pb.y))
        for bone in shadow_bones(bones, sitting):
            self._draw_bone(p, cam, bone, ink)

        # the figure, far parts first so near parts cover them
        items = [(cam.project(b.center).depth, 0, b) for b in balls]
        items += [((cam.project(b.a).depth + cam.project(b.b).depth) / 2.0, 1, b) for b in bones]
        items.sort(key=lambda item: item[0], reverse=True)
        for _depth, is_bone, part in items:
            if is_bone:
                self._draw_bone(p, cam, part, ink)
            else:
                self._draw_ball(p, cam, part, ink)

        self._draw_labels(p)
        p.end()

    def _draw_labels(self, p: "QPainter") -> None:
        f = QFont()
        f.setPointSize(10)
        p.setFont(f)
        live = self._pose_active()
        if live and self._pose_fresh():
            text, color = "Model: camera pose", self.COLOR_CAMERA
        elif live:
            text, color = "Model: camera pose · no person seen", "#FFB74D"
        else:
            text, color = "Model: encoders", "#8a93a1"
        p.setPen(QColor(color))
        p.drawText(QRectF(0.0, 4.0, self.width() - 8.0, 16.0), Qt.AlignmentFlag.AlignRight, text)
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
        f.setPointSize(9)
        p.setFont(f)
        p.setPen(QColor("#8a93a1"))
        h = self.height()
        p.drawText(8, h - 6, "Rotate: drag · Zoom: wheel · Reset: right double-click")
        if self._drag_enabled and not live:
            p.drawText(8, h - 20, "Drag the leg to move it · double-click: auto motion")

    @staticmethod
    def _fmt(v: float, signed: bool = False) -> str:
        if not math.isfinite(v):
            return "—"
        return f"{v:+.1f}°" if signed else f"{v:.1f}°"
