"""
Figure Panel — 2D | 3D Switch for the Stick Figure

Holds the two figure views of the interface and a segmented "2D | 3D" switch:

* 2D: the side-view stick figure with the protractors, the dashed camera leg and leg
  dragging in the simulator (``stick_figure_2d.py``);
* 3D: the mobile app's rigged 3D character in a QWebEngineView
  (``figure_web_view.py``): it follows the camera, or the encoders when there is none.
  Without QtWebEngine (``pip install PyQt6-WebEngine``) the 3D button is disabled.

2D is the default. Only the visible view is fed and repainted, so the hidden one costs
nothing; the panel remembers the latest data and hands it to a view when it is shown.
Switching views never touches the serial thread, the camera, the recording or the RMSE
comparison: they are driven by the main window, not by the views.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
from typing import Optional, Sequence

from PyQt6.QtCore import pyqtSignal
from PyQt6.QtWidgets import (
    QButtonGroup,
    QHBoxLayout,
    QPushButton,
    QStackedWidget,
    QVBoxLayout,
    QWidget,
)

from .body_motion import Landmark
from .figure_web_view import WEBENGINE_AVAILABLE, Figure3DWebView
from .stick_figure_2d import StickFigure2DWidget

MODE_2D, MODE_3D = "2d", "3d"


class FigurePanel(QWidget):
    """The stick figure with a 2D | 3D switch (same data API as the figure widgets)."""

    knee_dragged = pyqtSignal(float)
    auto_requested = pyqtSignal()
    mode_changed = pyqtSignal(str)

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.view_2d = StickFigure2DWidget()
        self.view_3d = Figure3DWebView() if WEBENGINE_AVAILABLE else None
        views = [self.view_2d] + ([self.view_3d] if self.view_3d is not None else [])
        for view in views:
            view.knee_dragged.connect(self.knee_dragged)
            view.auto_requested.connect(self.auto_requested)
        self._stack = QStackedWidget()
        self._stack.addWidget(self.view_2d)
        if self.view_3d is not None:
            self._stack.addWidget(self.view_3d)

        self.button_2d = QPushButton("2D")
        self.button_3d = QPushButton("3D")
        self._group = QButtonGroup(self)
        self._group.setExclusive(True)
        row = QHBoxLayout()
        row.setSpacing(0)
        row.addStretch(1)
        for button, role in ((self.button_2d, "left"), (self.button_3d, "right")):
            button.setCheckable(True)
            button.setAutoDefault(False)
            button.setFixedWidth(64)
            button.setProperty("segment", role)
            self._group.addButton(button)
            row.addWidget(button)
        row.addStretch(1)
        self.button_2d.setChecked(True)
        if self.view_3d is None:
            self.button_3d.setEnabled(False)
            self.button_3d.setToolTip(
                "The 3D view needs QtWebEngine: pip install PyQt6-WebEngine")
        self.button_2d.clicked.connect(lambda: self.set_mode(MODE_2D))
        self.button_3d.clicked.connect(lambda: self.set_mode(MODE_3D))

        lay = QVBoxLayout(self)
        lay.setContentsMargins(0, 0, 0, 0)
        lay.addLayout(row)
        lay.addWidget(self._stack, 1)

        self._mode = MODE_2D
        self._values = (math.nan, math.nan, "", math.nan, math.nan)
        self._sitting = False
        self._drag_enabled = False
        self._landmarks: Optional[Sequence[Landmark]] = None
        self._world: Optional[Sequence[Landmark]] = None
        self._aspect = 16.0 / 9.0
        self._camera_active = False

    # ---- mode ----------------------------------------------------------------
    @property
    def mode(self) -> str:
        return self._mode

    def set_mode(self, mode: str) -> None:
        """Shows the 2D or the 3D view; the view that was hidden is brought up to date."""
        if mode not in (MODE_2D, MODE_3D):
            raise ValueError(f"unknown figure mode: {mode!r}")
        if mode == MODE_3D and self.view_3d is None:
            mode = MODE_2D  # no QtWebEngine: stay in 2D
        self.button_2d.setChecked(mode == MODE_2D)
        self.button_3d.setChecked(mode == MODE_3D)
        if mode == self._mode:
            return
        self._mode = mode
        self._stack.setCurrentWidget(self.view_2d if mode == MODE_2D else self.view_3d)
        self._push_state()
        self.mode_changed.emit(mode)

    @property
    def active_view(self) -> QWidget:
        return self.view_2d if self._mode == MODE_2D else self.view_3d

    def _push_state(self) -> None:
        """Hands the remembered data to the view that is now visible."""
        view = self.active_view
        view.set_sitting(self._sitting)
        view.set_drag_enabled(self._drag_enabled)
        view.set_values(*self._values)
        if self._mode == MODE_3D:
            if self._camera_active:
                view.set_camera_pose(self._landmarks, self._aspect, self._world)
            else:
                view.clear_camera_pose()

    # ---- the figure API used by the main window --------------------------------
    def set_values(self, enc_left: float, enc_right: float, cam_side: str,
                   cam_knee: float, cam_ankle: float) -> None:
        self._values = (enc_left, enc_right, cam_side, cam_knee, cam_ankle)
        self.active_view.set_values(*self._values)

    def set_sitting(self, sitting: bool) -> None:
        self._sitting = sitting
        self.active_view.set_sitting(sitting)

    def set_drag_enabled(self, enabled: bool) -> None:
        self._drag_enabled = enabled
        self.active_view.set_drag_enabled(enabled)

    def set_camera_pose(self, landmarks: Optional[Sequence[Landmark]], aspect: float,
                        world_landmarks: Optional[Sequence[Landmark]] = None,
                        t: Optional[float] = None) -> None:
        """
        Only the 3D view copies the person; the 2D view shows the camera leg angles.

        ``t`` is the camera frame's time on the ``time.perf_counter`` clock.
        """
        self._camera_active = True
        self._landmarks, self._world, self._aspect = landmarks, world_landmarks, aspect
        if self._mode == MODE_3D and self.view_3d is not None:
            self.view_3d.set_camera_pose(landmarks, aspect, world_landmarks, t)

    def clear_camera_pose(self) -> None:
        self._camera_active = False
        self._landmarks = self._world = None
        if self.view_3d is not None:
            self.view_3d.clear_camera_pose()

    def reset_view(self) -> None:
        if self.view_3d is not None:
            self.view_3d.reset_view()
