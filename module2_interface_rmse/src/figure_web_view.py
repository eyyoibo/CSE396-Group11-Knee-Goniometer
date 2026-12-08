"""
Figure Web View — the 3D Character in a QWebEngineView

Shows the mobile app's rigged 3D character (assets/sim3d/: three.js, the low-poly boy
model and the retargeting code, bundled into one offline file). Python does the motion
maths (body_motion.py) and sends the page one compact JSON call per update; the page
only poses the rig and draws it:

* encoders only: the character stands and its knees follow the two encoders;
* camera running: it copies the person (both legs, torso, arms, head); with "Knees from
  the encoders" ticked (default) the knee angles are still the encoders' and the leg
  the camera measures is drawn dashed beside the matching leg.

Mouse: drag = orbit, wheel = zoom, double click or "Reset view" = the three-quarter view.
The view is only built and fed while it is visible, so the 2D view and the rest of the
interface never pay for it. If QtWebEngine is not installed ``WEBENGINE_AVAILABLE`` is
False and the panel disables the 3D button.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import json
import math
import time
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

from PyQt6.QtCore import QTimer, QUrl, pyqtSignal
from PyQt6.QtWidgets import QCheckBox, QHBoxLayout, QLabel, QPushButton, QVBoxLayout, QWidget

from .body_motion import (
    BodyFrame,
    BodyMotion,
    Landmark,
    image_landmarks_from_world,
    synthetic_world_landmarks,
    to_scene,
)

try:  # QtWebEngine is a separate package (PyQt6-WebEngine)
    from PyQt6.QtWebEngineCore import QWebEnginePage
    from PyQt6.QtWebEngineWidgets import QWebEngineView
    WEBENGINE_AVAILABLE = True
except ImportError:  # pragma: no cover
    QWebEnginePage = object  # type: ignore
    QWebEngineView = object  # type: ignore
    WEBENGINE_AVAILABLE = False

ASSET_DIR = Path(__file__).resolve().parent.parent / "assets" / "sim3d"
PAGE_FILE = "index.html"
BUNDLE_FILE = "sim3d.bundle.js"
SEND_INTERVAL_MS = 33  # at most ~30 updates per second go to the page
POSE_STALE_S = 0.5  # without a new camera frame for this long, the person counts as lost
STATUS_PREFIX = "SIM3D_STATUS "
DEFAULT_ASPECT = 16.0 / 9.0


class _Page(QWebEnginePage):  # type: ignore[misc]
    """A web page that reports the status messages of sim3d.ts."""

    status = pyqtSignal(dict)

    def javaScriptConsoleMessage(self, level, message, line, source) -> None:  # noqa: N802
        if message.startswith(STATUS_PREFIX):
            try:
                self.status.emit(json.loads(message[len(STATUS_PREFIX):]))
            except ValueError:
                pass
            return
        super().javaScriptConsoleMessage(level, message, line, source)


def pose_call(frame: BodyFrame, knees: Optional[Tuple[float, float]],
              camera: Optional[Tuple[str, float]]) -> str:
    """
    The JavaScript that poses the page's character with ``frame``.

    The page wants MediaPipe world axes (x, y down, z away from the camera): the scene
    frame of ``BodyFrame`` converted back (the conversion is its own inverse).
    """
    flat: List[float] = []
    for p in frame.points:
        flat.extend(round(c, 4) for c in to_scene(p))
    knee_arg: Any = None
    if knees is not None:
        knee_arg = {"left": knees[0] if math.isfinite(knees[0]) else None,
                    "right": knees[1] if math.isfinite(knees[1]) else None}
    cam_arg: Any = None
    if camera is not None and camera[0] in ("left", "right") and math.isfinite(camera[1]):
        cam_arg = {"side": camera[0], "knee": round(camera[1], 2)}
    root = [round(c, 4) for c in frame.root]
    return (f"window.sim3d&&window.sim3d.pose({json.dumps(flat)},null,"
            f"{json.dumps(knee_arg)},{json.dumps(root)},{json.dumps(cam_arg)})")


class Figure3DWebView(QWidget):
    """The 3D character with a "Knees from the encoders" option and a reset button."""

    # Same signals as the 2D figure; the 3D character cannot be dragged.
    knee_dragged = pyqtSignal(float)
    auto_requested = pyqtSignal()

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setMinimumSize(260, 300)
        self.knees_check = QCheckBox("Knees from the encoders")
        self.knees_check.setChecked(True)
        self.knees_check.setToolTip(
            "On: the knee angles are the encoders' and the camera's leg is drawn dashed.\n"
            "Off: the whole figure copies the camera.")
        self.reset_button = QPushButton("Reset view")
        self.reset_button.setAutoDefault(False)
        self.reset_button.clicked.connect(self.reset_view)
        self.message = QLabel("")
        self.message.setWordWrap(True)
        self.message.setVisible(False)
        top = QHBoxLayout()
        top.addWidget(self.knees_check)
        top.addStretch(1)
        top.addWidget(self.reset_button)
        self._lay = QVBoxLayout(self)
        self._lay.setContentsMargins(0, 0, 0, 0)
        self._lay.addLayout(top)
        self._lay.addWidget(self.message)

        self._view: Optional[QWebEngineView] = None
        self._page: Optional[_Page] = None
        self._ready = False
        self._motion = BodyMotion()
        self._timer = QTimer(self)
        self._timer.setInterval(SEND_INTERVAL_MS)
        self._timer.timeout.connect(self._tick)
        self.sent_frames = 0

        self._enc: Tuple[float, float] = (math.nan, math.nan)
        self._cam_side, self._cam_knee = "", math.nan
        self._sitting = False
        self._camera_active = False
        self._landmarks: Optional[Sequence[Landmark]] = None
        self._world: Optional[Sequence[Landmark]] = None
        self._aspect = DEFAULT_ASPECT
        self._cam_time = -math.inf
        self._latest = None
        self._dirty = False

    # ---- state fed by the main window --------------------------------------------
    def set_values(self, enc_left: float, enc_right: float, cam_side: str,
                   cam_knee: float, cam_ankle: float) -> None:
        self._enc = (enc_left, enc_right)
        self._cam_side, self._cam_knee = cam_side, cam_knee

    def set_sitting(self, sitting: bool) -> None:
        self._sitting = sitting

    def set_drag_enabled(self, enabled: bool) -> None:
        """Nothing to drag in 3D (the simulator's leg is dragged in the 2D view)."""

    def set_camera_pose(self, landmarks: Optional[Sequence[Landmark]], aspect: float,
                        world_landmarks: Optional[Sequence[Landmark]] = None,
                        t: Optional[float] = None) -> None:
        """
        One camera frame; ``landmarks`` None = the person was not found.

        The motion filters advance here, once per camera frame and with the frame's own
        time ``t`` (seconds on the ``time.perf_counter`` clock, as in the camera sample),
        not on the display timer: feeding them the same frame again would look like
        "no movement" followed by a jump and make the figure jitter and lag.
        """
        t = time.perf_counter() if t is None else t
        self._camera_active = True
        self._landmarks, self._world, self._aspect = landmarks, world_landmarks, aspect
        if landmarks is not None:
            self._cam_time = t
        self._latest = self._advance(t, landmarks, world_landmarks, aspect)
        self._dirty = True

    def clear_camera_pose(self) -> None:
        """The camera stopped: back to the encoder-driven character."""
        if self._camera_active:
            self._motion.reset()
        self._camera_active = False
        self._landmarks = self._world = None
        self._cam_time = -math.inf
        self._latest = None

    def reset_view(self) -> None:
        self._run_js("window.sim3d&&window.sim3d.reset()")

    # ---- the page --------------------------------------------------------------------
    def _ensure_view(self) -> None:
        """Builds the web view the first time it is shown (starts Chromium only then)."""
        if self._view is not None:
            return
        if not (ASSET_DIR / BUNDLE_FILE).is_file():
            self._show_message(f"3D page missing: {ASSET_DIR / BUNDLE_FILE}")
            return
        self._view = QWebEngineView()
        self._page = _Page(self._view)
        self._page.status.connect(self._on_status)
        self._view.setPage(self._page)
        self._lay.addWidget(self._view, 1)
        self._view.load(QUrl.fromLocalFile(str(ASSET_DIR / PAGE_FILE)))

    def _on_status(self, status: Dict[str, Any]) -> None:
        if status.get("state") == "ready":
            self._ready = True
            self._show_message("")
        else:
            self._ready = False
            self._show_message(str(status.get("message", "The 3D page failed.")))

    def _show_message(self, text: str) -> None:
        self.message.setText(text)
        self.message.setVisible(bool(text))

    def _run_js(self, script: str) -> None:
        if self._page is not None:
            self._page.runJavaScript(script)

    def showEvent(self, event) -> None:  # noqa: N802 (Qt override)
        super().showEvent(event)
        self._ensure_view()
        self._timer.start()

    def hideEvent(self, event) -> None:  # noqa: N802 (Qt override)
        super().hideEvent(event)
        self._timer.stop()  # a hidden view is paused: no maths, no JavaScript

    # ---- one update ----------------------------------------------------------------
    def _advance(self, t: float, landmarks: Optional[Sequence[Landmark]],
                 world: Optional[Sequence[Landmark]], aspect: float
                 ) -> Tuple[BodyFrame, Optional[Tuple[float, float]],
                            Optional[Tuple[str, float]]]:
        """Moves the motion filters to time ``t`` and returns what the page should draw."""
        from_encoders = self.knees_check.isChecked() if self._camera_active else True
        if not self._camera_active and not any(math.isfinite(v) for v in self._enc):
            from_encoders = False  # nothing connected yet: the rest pose
        self._motion.knees_from_encoders = from_encoders
        knees = self._enc if from_encoders else (math.nan, math.nan)
        frame = self._motion.update(t, landmarks, world, aspect, knees)
        camera = ((self._cam_side, self._cam_knee)
                  if self._camera_active and from_encoders else None)
        return frame, (knees if from_encoders else None), camera

    def compute(self, now: float) -> Optional[Tuple[BodyFrame, Optional[Tuple[float, float]],
                                                    Optional[Tuple[str, float]]]]:
        """
        What to draw at ``now`` (see ``pose_call``), or None if nothing changed.

        With the camera running the frames are produced in ``set_camera_pose``; here only
        a camera that went quiet is handled (the person counts as lost: hold, then rest).
        Without a camera the encoders drive the character and it is advanced every call.
        """
        if self._camera_active:
            if now - self._cam_time >= POSE_STALE_S:
                self._latest = self._advance(now, None, None, self._aspect)
                self._dirty = True
            if not self._dirty:
                return None
            self._dirty = False
            return self._latest
        left, right = (v if math.isfinite(v) else 0.0 for v in self._enc)
        if not any(math.isfinite(v) for v in self._enc):
            return self._advance(now, None, None, DEFAULT_ASPECT)
        world = synthetic_world_landmarks(left, right, self._sitting)
        return self._advance(now, image_landmarks_from_world(world, DEFAULT_ASPECT), world,
                             DEFAULT_ASPECT)

    def _tick(self) -> None:
        if not self._ready or not self.isVisible():
            return
        drawn = self.compute(time.perf_counter())
        if drawn is None:
            return
        self._run_js(pose_call(*drawn))
        self.sent_frames += 1
