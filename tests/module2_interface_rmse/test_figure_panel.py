"""Tests for the 2D | 3D switch of module2_interface_rmse.src.figure_panel (offscreen Qt)."""

import math
import os

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pytest.importorskip("PyQt6")

from PyQt6.QtWidgets import QApplication  # noqa: E402

from module2_interface_rmse.src.figure_panel import MODE_2D, MODE_3D, FigurePanel  # noqa: E402
from module2_interface_rmse.src.pose_retarget import synthetic_landmarks  # noqa: E402
from module2_interface_rmse.src.figure3d import encoder_pose  # noqa: E402


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


@pytest.fixture
def panel(app):
    widget = FigurePanel()
    widget.resize(400, 500)
    return widget


def test_starts_in_2d(panel):
    assert panel.mode == MODE_2D
    assert panel.button_2d.isChecked() and not panel.button_3d.isChecked()
    assert panel.active_view is panel.view_2d


def test_buttons_switch_the_view(panel):
    panel.button_3d.click()
    assert panel.mode == MODE_3D and panel.active_view is panel.view_3d
    panel.button_2d.click()
    assert panel.mode == MODE_2D


def test_unknown_mode_is_rejected(panel):
    with pytest.raises(ValueError):
        panel.set_mode("4d")


def test_hidden_view_is_not_fed_but_catches_up_when_shown(panel):
    panel.set_values(30.0, 40.0, "left", 35.0, 5.0)
    assert panel.view_3d.enc_left != 30.0  # the 3D view is hidden: untouched
    panel.set_mode(MODE_3D)
    assert panel.view_3d.enc_left == 30.0 and panel.view_3d.cam_knee == 35.0
    panel.set_values(60.0, 10.0, "left", 55.0, 0.0)
    assert panel.view_2d.enc_left == 30.0  # now the 2D view is the hidden one
    panel.set_mode(MODE_2D)
    assert panel.view_2d.enc_left == 60.0


def test_camera_pose_reaches_the_3d_view_after_switching(panel):
    lm = synthetic_landmarks(encoder_pose(50.0, 50.0), 16 / 9)
    panel.set_camera_pose(lm, 16 / 9)
    assert panel.view_3d._pose is None  # hidden: not processed
    panel.set_mode(MODE_3D)
    assert panel.view_3d._pose is not None
    panel.clear_camera_pose()
    assert panel.view_3d._pose is None


def test_drag_and_posture_survive_a_switch(panel):
    panel.set_drag_enabled(True)
    panel.set_sitting(True)
    panel.set_mode(MODE_3D)
    assert panel.view_3d._drag_enabled and panel.view_3d.sitting
    panel.set_mode(MODE_2D)
    assert panel.view_2d._drag_enabled and panel.view_2d.sitting


def test_leg_drag_signal_is_forwarded_from_both_views(panel):
    got = []
    panel.knee_dragged.connect(got.append)
    panel.view_2d.knee_dragged.emit(12.0)
    panel.view_3d.knee_dragged.emit(34.0)
    assert got == [12.0, 34.0] and all(math.isfinite(v) for v in got)
