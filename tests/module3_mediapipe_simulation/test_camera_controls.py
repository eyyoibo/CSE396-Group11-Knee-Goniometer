"""
Tests for camera_controls (issue #75) with a simulated webcam driver.

The simulated driver mirrors what the team's two webcams did: some report
the exposure auto mode really uses (camera 1 on Media Foundation), others
report a wrong one (both cameras on DirectShow); neither exposes focus.
"""

import math

import numpy as np
import pytest

from module3_mediapipe_simulation.src import camera_controls as cc


class FakeDriver:
    """
    A webcam whose image brightness follows the exposure.

    Manual brightness = auto_brightness * 2 ** (exposure - true_exposure),
    clipped to 255; an exposure longer than one frame period lowers the FPS
    (frame time = max(1/30 s, 2 ** exposure s)). The blue/red ratio is
    true_wb / wb_temperature in manual white balance, 1 in auto.
    """

    def __init__(self, true_exposure=-11.0, reported_exposure=None, auto_brightness=140.0,
                 exposure_supported=True, wb_supported=True, true_wb=5000.0,
                 reported_wb=None, focus_supported=False):
        self.t = 0.0
        self.true_exposure = true_exposure
        self.auto_brightness = auto_brightness
        self.true_wb = true_wb
        self.exposure_supported = exposure_supported
        self.wb_supported = wb_supported
        self.focus_supported = focus_supported
        self.props = {
            cc.PROP_AUTO_EXPOSURE: cc.AUTO_EXPOSURE_AUTO,
            cc.PROP_EXPOSURE: reported_exposure if reported_exposure is not None
            else true_exposure,
            cc.PROP_AUTO_WB: 1.0 if wb_supported else -1.0,
            cc.PROP_WB_TEMPERATURE: (reported_wb or true_wb) if wb_supported else -1.0,
            cc.PROP_AUTOFOCUS: 1.0 if focus_supported else -1.0,
            cc.PROP_FOCUS: 40.0 if focus_supported else -1.0,
        }
        self.sets = []

    def clock(self):
        return self.t

    def get(self, prop):
        return self.props.get(prop, -1.0)

    def set(self, prop, value):
        self.sets.append((prop, value))
        if prop in (cc.PROP_AUTO_EXPOSURE, cc.PROP_EXPOSURE) and not self.exposure_supported:
            return False
        if prop in (cc.PROP_AUTO_WB, cc.PROP_WB_TEMPERATURE) and not self.wb_supported:
            return False
        if prop in (cc.PROP_AUTOFOCUS, cc.PROP_FOCUS) and not self.focus_supported:
            return False
        self.props[prop] = float(value)
        return True

    @property
    def manual_exposure(self):
        return self.props[cc.PROP_AUTO_EXPOSURE] == cc.AUTO_EXPOSURE_MANUAL

    def read(self):
        if self.manual_exposure:
            exposure = self.props[cc.PROP_EXPOSURE]
            frame_time = max(1 / 30, 2.0 ** exposure)
            brightness = min(255.0, self.auto_brightness * 2.0 ** (exposure - self.true_exposure))
        else:
            frame_time, brightness = 1 / 30, self.auto_brightness
        self.t += frame_time
        ratio = 1.0
        if self.wb_supported and self.props[cc.PROP_AUTO_WB] == 0:
            ratio = self.true_wb / self.props[cc.PROP_WB_TEMPERATURE]
        frame = np.empty((8, 8, 3), np.float32)
        red = brightness / (0.114 * ratio + 0.587 + 0.299)  # keeps grey = brightness
        frame[..., 0], frame[..., 1], frame[..., 2] = red * ratio, red, red
        return True, frame


def _apply(driver, **settings):
    return cc.apply_controls(driver, cc.ControlSettings(**settings), clock=driver.clock)


def test_honest_driver_is_locked_at_the_reported_exposure():
    d = FakeDriver(true_exposure=-11.0)
    report = _apply(d)
    r = report.results["exposure"]
    assert r.mode == "locked" and r.value == -11.0
    assert "reported" in r.detail
    assert d.manual_exposure and d.props[cc.PROP_EXPOSURE] == -11.0
    assert "exposure" in report.changed


def test_wrong_report_is_corrected_from_the_brightness():
    # DirectShow case: reports -6 while auto mode uses about -9.
    d = FakeDriver(true_exposure=-9.0, reported_exposure=-6.0)
    r = _apply(d).results["exposure"]
    assert r.mode == "locked" and r.value == -9.0
    assert "brightness" in r.detail
    ok, frame = d.read()
    assert frame[..., 1].mean() == pytest.approx(140.0, rel=0.15)


def test_exposure_too_long_for_the_frame_rate_keeps_auto():
    # Dim room: auto mode needs 1/8 s, which would drop the camera to 8 FPS.
    d = FakeDriver(true_exposure=-3.0, reported_exposure=-6.0)
    r = _apply(d).results["exposure"]
    assert r.mode == "rejected" and "auto-exposure kept" in r.detail
    assert d.props[cc.PROP_AUTO_EXPOSURE] == cc.AUTO_EXPOSURE_AUTO


def test_driver_refusing_manual_exposure():
    d = FakeDriver(exposure_supported=False)
    report = _apply(d)
    assert report.results["exposure"].mode == "unsupported"
    assert "exposure" not in report.changed


def test_white_balance_locked_when_colour_holds_and_rejected_when_not():
    d = FakeDriver(true_wb=5000.0)
    report = _apply(d)
    assert report.results["white_balance"].mode == "locked"
    assert report.results["white_balance"].value == 5000.0

    d = FakeDriver(true_wb=6500.0, reported_wb=4500.0)  # reported value is wrong
    r = _apply(d).results["white_balance"]
    assert r.mode == "rejected" and d.props[cc.PROP_AUTO_WB] == 1


def test_missing_white_balance_and_focus_are_reported():
    d = FakeDriver(wb_supported=False, focus_supported=False)
    report = _apply(d)
    assert report.results["white_balance"].mode == "unsupported"
    assert report.results["focus"].mode == "unsupported"
    assert "fixed-focus" in report.results["focus"].detail
    assert report.summary() == ("exposure locked -11, white balance unsupported, "
                                "focus unsupported")


def test_focus_lock_and_manual_value():
    d = FakeDriver(focus_supported=True)
    assert _apply(d).results["focus"].mode == "locked"
    assert d.props[cc.PROP_AUTOFOCUS] == 0
    d = FakeDriver(focus_supported=True)
    r = _apply(d, focus=25).results["focus"]
    assert r.mode == "manual" and r.value == 25


def test_manual_exposure_value():
    d = FakeDriver()
    r = _apply(d, exposure=-7, white_balance="auto", focus="auto").results["exposure"]
    assert r.mode == "manual" and r.value == -7 and d.props[cc.PROP_EXPOSURE] == -7


def test_all_auto_touches_nothing():
    d = FakeDriver()
    report = _apply(d, exposure="auto", white_balance="auto", focus="auto")
    assert d.sets == [] and report.changed == []
    assert all(r.mode == "auto" for r in report.results.values())


def test_restore_auto_undoes_every_lock():
    d = FakeDriver(focus_supported=True)
    report = _apply(d)
    assert sorted(report.changed) == ["exposure", "focus", "white_balance"]
    cc.restore_auto(d, report)
    assert d.props[cc.PROP_AUTO_EXPOSURE] == cc.AUTO_EXPOSURE_AUTO
    assert d.props[cc.PROP_AUTO_WB] == 1 and d.props[cc.PROP_AUTOFOCUS] == 1
    assert report.changed == []
    cc.restore_auto(d, None)  # nothing applied: no error


def test_as_dict_for_the_run_info():
    d = FakeDriver(wb_supported=False)
    info = _apply(d).as_dict()
    assert info["exposure"]["mode"] == "locked" and info["exposure"]["value"] == -11.0
    assert info["white_balance"] == {"mode": "unsupported", "value": None,
                                     "detail": "driver has no white balance control"}


def test_parse_setting():
    assert cc.parse_setting("Lock") == "lock" and cc.parse_setting("auto") == "auto"
    assert cc.parse_setting("-6") == -6.0
    with pytest.raises(ValueError):
        cc.parse_setting("dark")


def test_measure_without_frames():
    class Dead:
        def read(self):
            return False, None
    assert cc.measure(Dead(), 3) is None
    assert math.isnan(cc.measure(FakeDriver(), 1).fps)


def test_capture_rejects_unknown_backend():
    pytest.importorskip("cv2")
    from module3_mediapipe_simulation.src.camera_capture import CameraCapture

    with pytest.raises(ValueError):
        CameraCapture(0, backend="v4l2")
    assert CameraCapture(0, backend="dshow").backend == "dshow"


class LateWhiteDriver(FakeDriver):
    """Manual exposure looks right for a few frames, then the image turns white
    (camera 1 on DirectShow)."""

    def __init__(self, **kw):
        super().__init__(**kw)
        self.manual_reads = 0

    def read(self):
        ok, frame = super().read()
        if self.manual_exposure:
            self.manual_reads += 1
            if self.manual_reads > 15:
                frame[:] = 250.0
        else:
            self.manual_reads = 0
        return ok, frame


def test_exposure_that_does_not_hold_is_rejected():
    d = LateWhiteDriver()
    r = _apply(d, white_balance="auto", focus="auto").results["exposure"]
    assert r.mode == "rejected" and "auto-exposure kept" in r.detail
    assert d.props[cc.PROP_AUTO_EXPOSURE] == cc.AUTO_EXPOSURE_AUTO


def test_slow_exposures_are_not_tried():
    d = FakeDriver(true_exposure=-9.0, reported_exposure=-6.0)
    _apply(d, white_balance="auto", focus="auto")
    tried = [v for p, v in d.sets if p == cc.PROP_EXPOSURE]
    assert max(tried) <= -5  # 1/32 s: still 24 FPS or more at 30 FPS auto



def test_black_image_is_never_locked():
    # Lens cap on: locking now would be wrong once the cap comes off.
    d = FakeDriver(auto_brightness=5.0)
    report = cc.apply_controls(d, cc.ControlSettings(), d.clock)
    assert report.results["exposure"].mode == "rejected"
    assert "lens covered" in report.results["exposure"].detail
    assert report.results["white_balance"].mode == "rejected"
    assert report.changed == []
    assert d.props[cc.PROP_AUTO_EXPOSURE] == cc.AUTO_EXPOSURE_AUTO
    assert d.props[cc.PROP_AUTO_WB] == 1.0
