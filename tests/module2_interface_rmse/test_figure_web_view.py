"""
Tests for module2_interface_rmse.src.figure_web_view: what is sent to the 3D page.

The page itself is not started (no browser engine is needed): only the Python side that
decides what to draw is tested, with synthetic landmarks.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import json
import math
import os

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pytest.importorskip("PyQt6")
pytest.importorskip("PyQt6.QtWebEngineWidgets")

from PyQt6.QtWidgets import QApplication  # noqa: E402

from module2_interface_rmse.src.body_motion import (  # noqa: E402
    L_ANKLE, L_HIP, L_KNEE, R_ANKLE, R_HIP, R_KNEE, knee_flexion_deg,
    synthetic_world_landmarks, to_scene,
)
from module2_interface_rmse.src.figure3d import encoder_pose  # noqa: E402
from module2_interface_rmse.src.figure_web_view import (  # noqa: E402
    ASSET_DIR, BUNDLE_FILE, Figure3DWebView, pose_call,
)
from module2_interface_rmse.src.pose_retarget import synthetic_landmarks  # noqa: E402


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


@pytest.fixture
def view(app):
    return Figure3DWebView()  # never shown: no browser is started


def knee(frame, side):
    ids = (L_HIP, L_KNEE, L_ANKLE) if side == "left" else (R_HIP, R_KNEE, R_ANKLE)
    return knee_flexion_deg(*(frame.points[i] for i in ids))


def test_the_bundled_page_exists_offline():
    bundle = ASSET_DIR / BUNDLE_FILE
    assert bundle.is_file() and bundle.stat().st_size > 100_000
    assert (ASSET_DIR / "lowpolyboy.glb").is_file()
    assert "http" not in (ASSET_DIR / "index.html").read_text()  # no CDN


def test_the_encoders_drive_the_knees_when_there_is_no_camera(view):
    view.set_values(70.0, 35.0, "", math.nan, math.nan)
    frame = None
    for k in range(10):
        frame, knees, camera = view.compute(k / 30)
    assert knees == (70.0, 35.0) and camera is None
    assert knee(frame, "left") == pytest.approx(70.0, abs=1.0)
    assert knee(frame, "right") == pytest.approx(35.0, abs=1.0)


def test_nothing_connected_shows_the_rest_pose(view):
    frame, knees, camera = view.compute(0.0)
    assert frame.state == "resting" and knees is None and camera is None


def test_camera_with_encoder_knees_draws_the_camera_leg_dashed(view):
    view.set_values(80.0, 20.0, "left", 60.0, 2.0)
    lm = synthetic_landmarks(encoder_pose(60.0, 20.0), 16 / 9)
    for k in range(10):
        view.set_camera_pose(lm, 16 / 9, synthetic_world_landmarks(60.0, 20.0), t=k / 30)
        frame, knees, camera = view.compute(k / 30)
    assert knee(frame, "left") == pytest.approx(80.0, abs=1.0)  # the encoder, not the camera
    assert camera == ("left", 60.0)


def test_unticking_the_option_makes_the_figure_copy_the_camera(view):
    view.knees_check.setChecked(False)
    view.set_values(80.0, 20.0, "left", 60.0, 2.0)
    lm = synthetic_landmarks(encoder_pose(60.0, 60.0), 16 / 9)
    for k in range(120):
        view.set_camera_pose(lm, 16 / 9, synthetic_world_landmarks(60.0, 60.0), t=k / 30)
        frame, knees, camera = view.compute(k / 30)
    assert knees is None and camera is None
    assert knee(frame, "left") == pytest.approx(60.0, abs=3.0)


def test_a_lost_person_rests_but_the_encoder_knees_stay(view):
    view.set_values(50.0, 50.0, "left", 50.0, 0.0)
    lm = synthetic_landmarks(encoder_pose(50.0, 50.0), 16 / 9)
    world = synthetic_world_landmarks(50.0, 50.0)
    for k in range(10):
        view.set_camera_pose(lm, 16 / 9, world, t=k / 30)
        view.compute(k / 30)
    view.set_camera_pose(None, 16 / 9, None, t=10 / 30)
    frame = None
    for k in range(10, 300):
        drawn = view.compute(k / 30)
        frame = drawn[0] if drawn is not None else frame
    assert frame.state == "resting"
    assert knee(frame, "left") == pytest.approx(50.0, abs=1.0)


def test_the_filters_advance_once_per_camera_frame_not_per_display_tick(view):
    view.set_values(40.0, 40.0, "left", 40.0, 0.0)
    lm = synthetic_landmarks(encoder_pose(40.0, 40.0), 16 / 9)
    world = synthetic_world_landmarks(40.0, 40.0)
    view.set_camera_pose(lm, 16 / 9, world, t=0.0)
    assert view.compute(0.001) is not None  # the new frame is drawn once ...
    assert view.compute(0.034) is None  # ... and a tick without a new frame draws nothing
    assert view.compute(0.067) is None
    view.set_camera_pose(lm, 16 / 9, world, t=0.067)
    assert view.compute(0.068) is not None


def test_a_camera_that_goes_quiet_counts_as_a_lost_person(view):
    view.set_values(40.0, 40.0, "left", 40.0, 0.0)
    lm = synthetic_landmarks(encoder_pose(40.0, 40.0), 16 / 9)
    view.set_camera_pose(lm, 16 / 9, synthetic_world_landmarks(40.0, 40.0), t=0.0)
    view.compute(0.0)
    frame, _knees, _camera = view.compute(1.0)  # no frame for a second
    assert frame.state == "resting"


def test_pose_call_is_one_compact_json_call_in_mediapipe_axes(view):
    view.set_values(40.0, 40.0, "right", 30.0, 0.0)
    frame, knees, camera = view.compute(0.0)
    call = pose_call(frame, knees, camera)
    assert call.startswith("window.sim3d&&window.sim3d.pose(") and "\n" not in call
    args = json.loads("[" + call[len("window.sim3d&&window.sim3d.pose("):-1] + "]")
    flat, visibility, knee_arg, root, cam_arg = args
    assert len(flat) == 99 and visibility is None
    assert knee_arg == {"left": 40.0, "right": 40.0}
    assert len(root) == 3 and cam_arg is None
    # MediaPipe axes: y down, so the hip is above the knee (smaller y)
    assert flat[L_HIP * 3 + 1] < flat[L_KNEE * 3 + 1]
    back = to_scene((flat[L_KNEE * 3], flat[L_KNEE * 3 + 1], flat[L_KNEE * 3 + 2]))
    assert back == pytest.approx(frame.points[L_KNEE], abs=1e-3)


def test_pose_call_drops_unknown_values(view):
    frame, _k, _c = view.compute(0.0)
    call = pose_call(frame, (math.nan, 30.0), ("left", math.nan))
    assert '{"left": null, "right": 30.0}' in call and call.endswith(",null)")
