"""The side panel and the status bar must not move when their texts change.

Needs PyQt6 and pyqtgraph; runs on the offscreen Qt platform (no screen needed) and
is skipped when they are not installed.
"""

import os

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pytest.importorskip("PyQt6.QtWidgets")
pytest.importorskip("pyqtgraph")

from PyQt6.QtCore import QPoint  # noqa: E402
from PyQt6.QtWidgets import QApplication, QFormLayout, QGroupBox, QScrollArea  # noqa: E402

from module2_interface_rmse.src.main_window import MainWindow  # noqa: E402


@pytest.fixture(scope="module")
def window():
    app = QApplication.instance() or QApplication([])
    # The test must not open real cameras: the background scan can hang for longer than the
    # window waits for it on a PC with a camera that is busy or slow to open, and Qt then
    # aborts the whole test run while closing the window.
    with pytest.MonkeyPatch.context() as patch:
        patch.setattr(MainWindow, "scan_cameras", lambda self: None)
        win = MainWindow()
        win.resize(1440, 900)
        win.show()
        app.processEvents()
        yield win
        win.close()


def _geometry(win, widget):
    p = widget.mapTo(win, QPoint(0, 0))
    return (p.x(), p.y(), widget.width(), widget.height())


def _watched(win):
    return [win.left_angle_label, win.right_angle_label, win.camera_button, win.camera_status,
            win.record_button, win.start_button, win.connect_button, win.session_label,
            win.settings_status, win.record_label]


LONG_PATH = ("Recording → C:\\Users\\someone\\Documents\\CSE396\\recordings\\"
             "subject01_task02_20261207_153000.csv  (123456 rows)")


@pytest.mark.parametrize("target, texts", [
    ("camera_status", ["Camera off", "Opening camera and loading the pose model…",
                       "Camera on · 17 FPS · leg left · visibility 0.88",
                       "Camera on · 9 FPS · leg right · visibility 0.05",
                       "No camera responded. Close any app that might hold the camera and "
                       "press Rescan, or try another index."]),
    ("record_label", ["Not recording", LONG_PATH]),
    ("settings_status", ["Not connected", "Applied: R=50, F=1000, G=120, D=0, C=1"]),
    ("left_angle_label", ["—", "-180.00°", "7.1°", "122.06°"]),
    ("right_angle_label", ["—", "-180.00°", "7.1°", "122.06°"]),
    ("session_label", ["Disconnected",
                       "Streaming 50 Hz   ·   session 59:59   ·   REC 999,999 rows"]),
])
def test_changing_a_text_moves_nothing(window, target, texts):
    app = QApplication.instance()
    widget = getattr(window, target)
    original = widget.text()
    window.camera_status.setText("Camera off")
    app.processEvents()
    before = {id(w): _geometry(window, w) for w in _watched(window)}
    # the changing widget itself may not move or grow either
    for text in texts:
        widget.setText(text)
        app.processEvents()
        moved = [(w.text()[:20], before[id(w)], _geometry(window, w))
                 for w in _watched(window) if _geometry(window, w) != before[id(w)]]
        assert not moved, f"{target} = {text!r} moved {moved}"
    widget.setText(original)


def test_the_fields_of_the_settings_boxes_start_at_the_same_x(window):
    """Stream rate, Leg and Subject sit in different boxes but share one label column."""
    starts = {}
    for box in window.findChildren(QGroupBox):
        if box.title() not in ("Device settings (Module 1)", "Camera (Module 3)",
                               "Recording (CSV)"):
            continue
        form = box.findChildren(QFormLayout)[0]
        for row in range(form.rowCount()):
            field = form.itemAt(row, QFormLayout.ItemRole.FieldRole)
            label = form.itemAt(row, QFormLayout.ItemRole.LabelRole)
            if field is not None and label is not None and field.widget() is not None:
                starts[(box.title(), label.widget().text())] = _geometry(window, field.widget())[0]
    assert len(starts) >= 9
    assert len(set(starts.values())) == 1, starts


def test_section_titles_are_bold_and_their_contents_are_not(window):
    box = window.findChildren(QGroupBox)[0]
    assert box.font().bold()
    assert not window.camera_button.font().bold()
    assert not window.camera_status.font().bold()


def _side_scroll(win):
    return win.findChildren(QScrollArea)[0]


def test_the_side_panel_is_as_wide_as_its_content(window):
    """Nothing on the right of the side panel is cut off (the scroll bar is off)."""
    window.show()
    QApplication.processEvents()
    scroll = _side_scroll(window)
    assert scroll.widget().minimumSizeHint().width() <= scroll.viewport().width()
    assert scroll.horizontalScrollBar().maximum() == 0


def test_live_values_do_not_widen_or_shift_the_side_panel(window):
    """Connecting fills the labels with numbers; the panel must stay exactly where it is."""
    scroll = _side_scroll(window)
    before = (scroll.width(), scroll.widget().minimumSizeHint().width())
    window.left_angle_label.setText("-188.88°")
    window.right_angle_label.setText("-188.88°")
    window.left_count_label.setText("counts 1,234,567")
    window.right_count_label.setText("counts 1,234,567")
    for label in list(window.cmp.values()) + list(window.health.values()):
        label.setText("-12.34° [-20.10, 15.20] and a very long text")
    QApplication.processEvents()
    assert (scroll.width(), scroll.widget().minimumSizeHint().width()) == before
    assert scroll.horizontalScrollBar().value() == 0


def test_the_big_numbers_stay_bold(window):
    assert window.left_angle_label.font().bold()
    assert window.cmp["mae"].font().bold()


def test_the_tests_do_not_scan_real_cameras(window):
    assert window._scanner is None
