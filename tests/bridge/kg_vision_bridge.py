"""
Runs the existing Python tests against the C code of the camera calculations.

This pytest plugin replaces the insides of the Module 3 Python modules with
calls to libkg before any test imports them. The test files stay unchanged, so
passing them shows that the C code behaves like the Python reference. The Python
modules themselves are left alone: they remain the reference and the live
program runs without a compiled library. Temporary, it goes away together with
the Python code. Build libkg first (see shared/libkg.py), then::

    python -m pytest -p tests.bridge.kg_vision_bridge tests/module3_mediapipe_simulation

The number of calls of every C function is printed at the end; a function that
was never called was not tested.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes as ct
import math
import time
from collections import Counter
from types import SimpleNamespace
from typing import Any, Callable, Iterable, List, Optional, Sequence, Tuple

import numpy as np

from module3_mediapipe_simulation.src import angle_calculator as ac
from module3_mediapipe_simulation.src import camera_controls as cc
from module3_mediapipe_simulation.src import landmark_filter as lf
from module3_mediapipe_simulation.src import pose_detector as pd
from shared import libkg

calls: Counter = Counter()
_D, _I, _B, _Z = ct.c_double, ct.c_int, ct.c_bool, ct.c_size_t
_DP = ct.POINTER(ct.c_double)


def _bind(name: str, restype: Any, *argtypes: Any) -> Callable[..., Any]:
    func = libkg.function(name, restype, *argtypes)
    calls[name] = 0

    def wrapper(*args: Any) -> Any:
        calls[name] += 1
        return func(*args)
    return wrapper


def _array(values: Iterable[float]) -> np.ndarray:
    return np.array(values, dtype=np.float64, order="C")


def _ptr(a: np.ndarray) -> Any:
    return a.ctypes.data_as(_DP)


# ---------------------------------------------------------------- angles
class _Point(ct.Structure):
    _fields_ = [("x", _D), ("y", _D)]


_knee = _bind("kg_knee_angle", _D, _Point, _Point, _Point)
_ankle = _bind("kg_ankle_angle", _D, _Point, _Point, _Point)
_pixels = _bind("kg_to_pixels", _Point, _D, _D, _I, _I)
_interp = _bind("kg_interpolate_angles", _I, _DP, _DP, _Z, _DP, _DP, _Z)
_zero_phase = _bind("kg_butterworth_zero_phase", _I, _DP, _Z, _D, _D, _DP)


class AngleCalculator:
    def compute_angle(self, hip: Any, knee: Any, ankle: Any) -> float:
        return _knee(_Point(*hip), _Point(*knee), _Point(*ankle))

    def compute_ankle_angle(self, knee: Any, ankle: Any, foot: Any) -> float:
        return _ankle(_Point(*knee), _Point(*ankle), _Point(*foot))

    def apply_butterworth_filter(self, signal: np.ndarray, cutoff_hz: float = 6.0,
                                 fs: float = 30.0, order: int = 2) -> np.ndarray:
        if order != 2:
            raise ValueError("only order=2 is implemented")
        x = _array(signal)
        out = np.empty_like(x)
        if _zero_phase(_ptr(x), len(x), cutoff_hz, fs, _ptr(out)) != 0:
            raise ValueError("cutoff_hz must be between 0 and fs/2")
        return out

    def interpolate_to_encoder_timestamps(self, camera_t: Any, angles: Any,
                                          encoder_t: Any) -> np.ndarray:
        t, a, q = _array(camera_t), _array(angles), _array(encoder_t)
        if len(t) and len(a) and len(t) != len(a):
            raise ValueError("camera_timestamps and camera_angles differ in length")
        out = np.empty_like(q)
        if _interp(_ptr(t), _ptr(a), min(len(t), len(a)), _ptr(q), _ptr(out), len(q)) != 0:
            raise ValueError("camera_timestamps must be strictly increasing")
        return out


# ---------------------------------------------------------------- filters
class _Biquad(ct.Structure):
    _fields_ = [(n, _D) for n in ("b0", "b1", "b2", "a1", "a2")]


class _Butterworth(ct.Structure):
    _fields_ = [("c", _Biquad), ("cutoff_hz", _D), ("effective_cutoff_hz", _D), ("fs", _D),
                ("z1", _D), ("z2", _D), ("last", _D), ("gap", _I), ("reset_after_gap", _I),
                ("started", _B)]


class _Median(ct.Structure):
    _fields_ = [("history", _DP), ("sorted", _DP), ("window", _Z), ("count", _Z), ("next", _Z),
                ("gap", _I), ("reset_after_gap", _I)]


class _Steady(ct.Structure):
    _fields_ = [("threshold", _D), ("shown", _D)]


_design = _bind("kg_butterworth_design", _I, _D, _D, ct.POINTER(_Biquad))
_bw_init = _bind("kg_butterworth_init", _I, ct.POINTER(_Butterworth), _D, _D, _I)
_bw_reset = _bind("kg_butterworth_reset", None, ct.POINTER(_Butterworth))
_bw_rate = _bind("kg_butterworth_set_sample_rate", _B, ct.POINTER(_Butterworth), _D)
_bw_update = _bind("kg_butterworth_update", _D, ct.POINTER(_Butterworth), _D)
_med_init = _bind("kg_median_init", _I, ct.POINTER(_Median), _DP, _Z, _I)
_med_reset = _bind("kg_median_reset", None, ct.POINTER(_Median))
_med_update = _bind("kg_median_update", _D, ct.POINTER(_Median), _D)
_steady_init = _bind("kg_steady_readout_init", None, ct.POINTER(_Steady), _D)
_steady_update = _bind("kg_steady_readout_update", _D, ct.POINTER(_Steady), _D)


def _number(value: Optional[float]) -> float:
    return math.nan if value is None else float(value)


def butterworth_lowpass_coefficients(cutoff_hz: float, fs: float
                                     ) -> Tuple[np.ndarray, np.ndarray]:
    c = _Biquad()
    if _design(cutoff_hz, fs, c) != 0:
        raise ValueError("cutoff_hz must be between 0 and fs/2")
    return np.array([c.b0, c.b1, c.b2]), np.array([1.0, c.a1, c.a2])


class OnlineButterworthFilter:
    def __init__(self, cutoff_hz: float = 6.0, fs: float = 30.0, order: int = 2,
                 reset_after_gap: int = 5) -> None:
        self._f = _Butterworth()
        if order != 2 or _bw_init(self._f, cutoff_hz, fs, reset_after_gap) != 0:
            raise ValueError("order must be 2 and cutoff_hz between 0 and fs/2")

    fs = property(lambda self: self._f.fs)
    cutoff_hz = property(lambda self: self._f.cutoff_hz,
                         lambda self, value: setattr(self._f, "cutoff_hz", value))
    effective_cutoff_hz = property(lambda self: self._f.effective_cutoff_hz)

    def set_sample_rate(self, fs: float) -> bool:
        return _bw_rate(self._f, _number(fs))

    def reset(self) -> None:
        _bw_reset(self._f)

    def update(self, value: float) -> float:
        return _bw_update(self._f, _number(value))


class OnlineMedianFilter:
    def __init__(self, window: int = 5, reset_after_gap: int = 5) -> None:
        self._f, self._buffer = _Median(), np.zeros(2 * max(window, 1))
        if _med_init(self._f, _ptr(self._buffer), max(window, 0), reset_after_gap) != 0:
            raise ValueError("window must be >= 1")

    def reset(self) -> None:
        _med_reset(self._f)

    def update(self, value: float) -> float:
        return _med_update(self._f, _number(value))


class SteadyReadout:
    def __init__(self, threshold: float = 0.8) -> None:
        self._r = _Steady()
        _steady_init(self._r, threshold)

    shown = property(lambda self: self._r.shown)

    def update(self, value: float) -> float:
        return _steady_update(self._r, value)


# ---------------------------------------------------------------- visibility
class _Landmark(ct.Structure):
    _fields_ = [(n, _D) for n in ("x", "y", "z", "visibility")]


class _Leg(ct.Structure):
    _fields_ = [(n, _I) for n in ("hip", "knee", "ankle", "foot_index")]


class _Gate(ct.Structure):
    _fields_ = [("enter", _D), ("exit", _D), ("valid", ct.c_uint32)]


class _Selector(ct.Structure):
    _fields_ = [("margin", _D), ("frames", _I), ("votes", _I), ("current", _I)]


_leg = _bind("kg_leg_landmark_indices", _I, _I, ct.POINTER(_Leg))
_all_visible = _bind("kg_all_visible", _B, _DP, _Z, _D)
_gate_init = _bind("kg_visibility_gate_init", _I, ct.POINTER(_Gate), _D, _D)
_gate_update = _bind("kg_visibility_gate_update", _B, ct.POINTER(_Gate), _I, _DP, _Z)
_gate_reset_group = _bind("kg_visibility_gate_reset_group", None, ct.POINTER(_Gate), _I)
_gate_reset = _bind("kg_visibility_gate_reset", None, ct.POINTER(_Gate))
_side_init = _bind("kg_side_selector_init", None, ct.POINTER(_Selector), _D, _I)
_side_update = _bind("kg_side_selector_update", _I, ct.POINTER(_Selector),
                     ct.POINTER(_Landmark))


class VisibilityGate:
    def __init__(self, enter: float = 0.6, exit: float = 0.4) -> None:
        self._g, self._groups = _Gate(), {}  # type: _Gate, Dict[str, int]
        if _gate_init(self._g, enter, exit) != 0:
            raise ValueError("need 0 <= exit <= enter <= 1")

    def _group(self, key: str) -> int:
        return self._groups.setdefault(key, len(self._groups))

    def update(self, key: str, visibilities: Iterable[float]) -> bool:
        v = _array(list(visibilities))
        return _gate_update(self._g, self._group(key), _ptr(v), len(v))

    def reset(self, key: Optional[str] = None) -> None:
        if key is None:
            _gate_reset(self._g)
        else:
            _gate_reset_group(self._g, self._group(key))


def _indices(self: Any, side: str) -> Tuple[int, int, int, int]:
    leg = _Leg()
    if _leg({"left": 0, "right": 1}.get(side.lower(), -1), leg) != 0:
        raise ValueError(f"Invalid side '{side}'. Must be 'left' or 'right'.")
    return leg.hip, leg.knee, leg.ankle, leg.foot_index


def _select_side(self: Any, landmarks: Sequence[Any]) -> str:
    if not hasattr(self, "_kg_selector"):
        self._kg_selector = _Selector()
        _side_init(self._kg_selector, self.side_switch_margin, self.side_switch_frames)
    lms = (_Landmark * 33)(*[_Landmark(0, 0, 0, getattr(p, "visibility", None) or 0.0)
                             for p in landmarks])
    return ("left", "right")[_side_update(self._kg_selector, lms)]


_python_check_visibility = pd.PoseDetector.check_visibility


def _check_visibility(self: Any, landmarks: Any, threshold: float = 0.6,
                      key: Optional[str] = None) -> bool:
    if key is None:
        v = _array([p.visibility for p in landmarks])
        return _all_visible(_ptr(v), len(v), threshold)
    return _python_check_visibility(self, landmarks, threshold, key)  # uses VisibilityGate


def to_pixels(point: Any, width: int, height: int) -> Tuple[float, float]:
    p = _pixels(point.x, point.y, width, height)
    return p.x, p.y


# ---------------------------------------------------------------- landmark filter
class _OneEuro(ct.Structure):
    _fields_ = [("min_cutoff_hz", _D), ("beta", _D), ("d_cutoff_hz", _D), ("no_step", _I),
                ("primed", _B), ("x", _D), ("dx", _D), ("t", _D)]


class _Smoother(ct.Structure):
    _fields_ = [("axis", _OneEuro * 3 * 33), ("reset_gap_s", _D), ("count", _Z),
                ("last_t", _D), ("started", _B)]


_euro_init = _bind("kg_one_euro_init", _I, ct.POINTER(_OneEuro), _D, _D, _D, _I)
_euro_reset = _bind("kg_one_euro_reset", None, ct.POINTER(_OneEuro))
_euro_update = _bind("kg_one_euro_update", _D, ct.POINTER(_OneEuro), _D, _D)
_smooth_init = _bind("kg_landmark_smoother_init", _I, ct.POINTER(_Smoother), _D, _D, _D, _D)
_smooth_reset = _bind("kg_landmark_smoother_reset", None, ct.POINTER(_Smoother))
_smooth_update = _bind("kg_landmark_smoother_update", _I, ct.POINTER(_Smoother),
                       ct.POINTER(_Landmark), _Z, _D, ct.POINTER(_Landmark))


class OneEuroFilter:
    def __init__(self, min_cutoff_hz: float = 1.0, beta: float = 2.0,
                 d_cutoff_hz: float = 1.0) -> None:
        self._f = _OneEuro()
        if _euro_init(self._f, min_cutoff_hz, beta, d_cutoff_hz, 0) != 0:
            raise ValueError("cutoffs must be > 0 and beta >= 0")

    def reset(self) -> None:
        _euro_reset(self._f)

    def update(self, value: float, t: float) -> float:
        return _euro_update(self._f, _number(value), t)


class LandmarkSmoother:
    def __init__(self, min_cutoff_hz: float = 1.0, beta: float = 2.0, d_cutoff_hz: float = 1.0,
                 reset_gap_s: float = 0.5) -> None:
        self._s = _Smoother()
        if _smooth_init(self._s, min_cutoff_hz, beta, d_cutoff_hz, reset_gap_s) != 0:
            raise ValueError("cutoffs must be > 0 and beta >= 0")

    def reset(self) -> None:
        _smooth_reset(self._s)

    def update(self, landmarks: Optional[Sequence[Any]], t: float) -> Optional[List[Any]]:
        if landmarks is None:
            return None
        n = len(landmarks)
        data = (_Landmark * n)(*[_Landmark(p.x, p.y, getattr(p, "z", 0.0) or 0.0,
                                           getattr(p, "visibility", 0.0) or 0.0)
                                 for p in landmarks])
        assert _smooth_update(self._s, data, n, t, data) == 0
        return [SimpleNamespace(x=p.x, y=p.y, z=p.z, visibility=p.visibility) for p in data]


# ---------------------------------------------------------------- camera policy
class _Means(ct.Structure):
    _fields_ = [("blue", _D), ("green", _D), ("red", _D)]


_GET = ct.CFUNCTYPE(_D, ct.c_void_p, _I)
_SET = ct.CFUNCTYPE(_B, ct.c_void_p, _I, _D)
_READ = ct.CFUNCTYPE(_B, ct.c_void_p, ct.POINTER(_Means))
_CLOCK = ct.CFUNCTYPE(_D, ct.c_void_p)


class _Driver(ct.Structure):
    _fields_ = [("ctx", ct.c_void_p), ("get", _GET), ("set", _SET), ("read", _READ),
                ("clock", _CLOCK)]


class _Setting(ct.Structure):
    _fields_ = [("kind", _I), ("value", _D)]


class _Settings(ct.Structure):
    _fields_ = [("exposure", _Setting), ("white_balance", _Setting), ("focus", _Setting),
                ("settle_s", _D), ("step_s", _D), ("measure_frames", _I), ("verify_s", _D),
                ("min_fps_ratio", _D), ("brightness_tolerance", _D)]


class _Result(ct.Structure):
    _fields_ = [("mode", _I), ("has_value", _B), ("value", _D), ("detail", ct.c_char * 160)]


class _Report(ct.Structure):
    _fields_ = [("exposure", _Result), ("white_balance", _Result), ("focus", _Result),
                ("exposure_changed", _B), ("white_balance_changed", _B), ("focus_changed", _B)]


class _Measurement(ct.Structure):
    _fields_ = [("brightness", _D), ("blue_red", _D), ("fps", _D)]


_CONTROLS = ("exposure", "white_balance", "focus")
_defaults = _bind("kg_camera_settings_default", None, ct.POINTER(_Settings))
_measure = _bind("kg_camera_measure", _B, ct.POINTER(_Driver), _I, ct.POINTER(_Measurement))
_apply = _bind("kg_camera_apply_controls", None, ct.POINTER(_Driver), ct.POINTER(_Settings),
               ct.POINTER(_Report))
_restore = _bind("kg_camera_restore_auto", None, ct.POINTER(_Driver), ct.POINTER(_Report))
_mode_name = _bind("kg_camera_mode_name", ct.c_char_p, _I)
_summary = _bind("kg_camera_report_summary", _I, ct.POINTER(_Report), ct.c_char_p, _Z)
_parse = _bind("kg_camera_setting_parse", _I, ct.c_char_p, ct.POINTER(_Setting))


def _driver(cap: Any, clock: Callable[[], float]) -> _Driver:
    def read(_: Any, means: Any) -> bool:
        ok, frame = cap.read()
        if not ok or frame is None:
            return False
        if means:
            small = frame[::4, ::4].astype(np.float32)
            m = means.contents
            m.blue, m.green, m.red = (float(small[..., i].mean()) for i in range(3))
        return True

    return _Driver(None, _GET(lambda _, p: _number(cap.get(p))),
                   _SET(lambda _, p, v: bool(cap.set(p, v))), _READ(read),
                   _CLOCK(lambda _: clock()))


class ControlReport(cc.ControlReport):
    """The Python report, filled from the C one that is kept for restore and summary."""

    def summary(self) -> str:
        text = ct.create_string_buffer(256)
        _summary(self._c, text, len(text))
        return text.value.decode()


def measure(cap: Any, frames: int, clock: Callable[[], float] = time.perf_counter) -> Any:
    m = _Measurement()
    if not _measure(_driver(cap, clock), frames, m):
        return None
    return cc._Measurement(m.brightness, m.blue_red, m.fps)


def apply_controls(cap: Any, settings: Any, clock: Callable[[], float] = time.perf_counter
                   ) -> ControlReport:
    s, c = _Settings(), _Report()
    _defaults(s)
    for name in _CONTROLS:
        value = getattr(settings, name)
        kind = {"lock": 0, "auto": 1}.get(value, 2) if isinstance(value, str) else 2
        setattr(s, name, _Setting(kind, 0.0 if isinstance(value, str) else value))
    for name in ("settle_s", "step_s", "measure_frames", "verify_s", "min_fps_ratio",
                 "brightness_tolerance"):
        setattr(s, name, getattr(settings, name))
    _apply(_driver(cap, clock), s, c)
    report = ControlReport()
    report._c = c
    for name in _CONTROLS:
        r = getattr(c, name)
        report.results[name] = cc.ControlResult(_mode_name(r.mode).decode(),
                                                r.value if r.has_value else None,
                                                r.detail.decode())
        if getattr(c, name + "_changed"):
            report.changed.append(name)
    return report


def restore_auto(cap: Any, report: Optional[ControlReport]) -> None:
    if report is not None:
        _restore(_driver(cap, time.perf_counter), report._c)
        report.changed.clear()


def parse_setting(text: str) -> Any:
    s = _Setting()
    if _parse(text.encode(), s) != 0:
        raise ValueError(f"expected 'auto', 'lock' or a number, got '{text}'")
    return ("lock", "auto", s.value)[s.kind]


# ---------------------------------------------------------------- patching
def _replace(module: Any, *items: Any) -> None:
    for item in items:
        assert hasattr(module, item.__name__), item.__name__
        setattr(module, item.__name__, item)


_replace(ac, AngleCalculator, OnlineButterworthFilter, OnlineMedianFilter,
         butterworth_lowpass_coefficients)
_replace(lf, OneEuroFilter, LandmarkSmoother, SteadyReadout, VisibilityGate)
_replace(pd, VisibilityGate, to_pixels)
pd.PoseDetector._indices = _indices
pd.PoseDetector.select_camera_facing_side = _select_side
pd.PoseDetector.check_visibility = _check_visibility
_replace(cc, measure, apply_controls, restore_auto, parse_setting, ControlReport)


def pytest_terminal_summary(terminalreporter: Any) -> None:
    terminalreporter.section("calls of the C code")
    unused: List[str] = [name for name, n in calls.items() if n == 0]
    terminalreporter.write_line(", ".join(f"{k} {n}" for k, n in calls.items() if n))
    terminalreporter.write_line("never called: " + (", ".join(unused) or "none"))
