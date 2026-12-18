"""
Camera Controls — Lock Exposure, White Balance and Focus of a Webcam

Auto-exposure and auto white balance keep re-adjusting while the subject
moves, so a still scene changes brightness (114 - 147 grey levels in the
baseline of issue #74) and the landmarks jitter with it. This module turns
the automatic controls off at the values they settled on, and checks with
the camera's own frames that the driver really did what it reported.

Drivers report and accept these properties very differently. Measured on
the team's two webcams (issue #75):

* Neither camera exposes focus through OpenCV (CAP_PROP_AUTOFOCUS and
  CAP_PROP_FOCUS read -1 and refuse writes): both are fixed-focus, so the
  "focus drift" was exposure and gain changing, not the lens.
* No camera reports the exposure auto mode is really using: locking the
  reported value gave 44 instead of 149 grey levels (camera 0, DirectShow)
  or a white image (camera 1), so the value has to be found from the image
  brightness instead, and checked again after it has been held for a while.
* Camera 1 turns white at every manual exposure, down to the driver minimum
  (213 vs 106 grey levels in auto), and camera 0 needs 1/8 s (8 instead of
  10 FPS) to match its auto brightness. On both the procedure below ends in
  "rejected" and leaves auto-exposure on, which is the correct outcome.

Hence the procedure, for exposure:

1. Let auto-exposure settle (``settle_s``) and measure the target brightness
   ``B*`` (mean grey level) and the frame rate.
2. Switch to manual at the exposure the driver reports and measure again.
3. If the brightness is off by more than ``max(15, 0.15 * B*)`` grey levels,
   search the exposure range by bisection (brightness grows with exposure)
   for the value whose brightness is closest to ``B*``. Values whose
   exposure time ``2 ** value`` s is longer than one frame at
   ``min_fps_ratio`` x the auto FPS are not tried: they would lower the FPS.
4. Hold the chosen value for ``verify_s`` and measure again: some drivers
   apply a new exposure only after several frames (camera 1 on DirectShow
   looked right for 0.3 s and then turned white). Accept only if the
   brightness is still within the tolerance and the frame rate stayed above
   ``min_fps_ratio`` of the auto rate; otherwise go back to auto and report
   why.

White balance is locked at the reported temperature and kept only if the
image colour (mean blue / red ratio) stays within 10 %. Focus is locked with
autofocus off where the driver supports it. Everything that was changed is
put back to automatic by :func:`restore_auto`, because many drivers keep
these settings for the next application that opens the camera.

The functions take any object with OpenCV's ``get(prop)``, ``set(prop,
value)`` and ``read()``, so they are tested with a simulated camera.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
import time
from dataclasses import dataclass, field
from typing import Any, Callable, Dict, List, Optional, Tuple, Union

import numpy as np

# OpenCV property ids (same values as cv2.CAP_PROP_*; kept here so the module
# and its tests do not need OpenCV).
PROP_FPS = 5
PROP_EXPOSURE = 15
PROP_WB_TEMPERATURE = 45
PROP_AUTO_EXPOSURE = 21
PROP_FOCUS = 28
PROP_AUTOFOCUS = 39
PROP_AUTO_WB = 44

# CAP_PROP_AUTO_EXPOSURE values understood by DirectShow and Media Foundation.
AUTO_EXPOSURE_MANUAL = 0.25
AUTO_EXPOSURE_AUTO = 0.75

# Exposure values tried by the search, in the drivers' log2-seconds scale
# (-6 = 1/64 s, -5 = 1/32 s); brightness grows with the value.
EXPOSURE_RANGE = (-13, -1)
# Mean grey level (0..255) below which nothing is locked: the camera sees
# (almost) nothing, e.g. a lens cap. A lit room gives 100 and more.
MIN_LOCK_BRIGHTNESS = 15.0

Setting = Union[str, float]  # "auto", "lock" or a number in driver units


@dataclass
class ControlSettings:
    """
    What to do with each automatic control when the camera opens.

    Each of ``exposure``, ``white_balance`` and ``focus`` is "lock" (let the
    automatic control settle, then hold that value), "auto" (leave the driver
    alone) or a number in the driver's units (exposure e.g. -6, white balance
    in kelvin, focus in driver steps).
    """

    exposure: Setting = "lock"
    white_balance: Setting = "lock"
    focus: Setting = "lock"
    settle_s: float = 1.5  # time auto controls get before the lock
    step_s: float = 0.35  # time a new value gets before it is measured
    measure_frames: int = 6  # frames averaged per brightness measurement
    verify_s: float = 1.0  # the chosen exposure is held this long, then re-measured
    min_fps_ratio: float = 0.8  # locked FPS must stay above this x auto FPS
    brightness_tolerance: float = 0.15  # relative, at least 15 grey levels


@dataclass
class ControlResult:
    """Outcome for one control, written to the run info and printed."""

    mode: str  # "auto", "locked", "manual", "unsupported" or "rejected"
    value: Optional[float] = None  # value in use, driver units
    detail: str = ""

    def as_dict(self) -> Dict[str, Any]:
        return {"mode": self.mode, "value": self.value, "detail": self.detail}


@dataclass
class _Measurement:
    brightness: float  # mean grey level 0..255
    blue_red: float  # mean blue / mean red
    fps: float


@dataclass
class ControlReport:
    """Results for exposure, white balance and focus, plus what to undo."""

    results: Dict[str, ControlResult] = field(default_factory=dict)
    changed: List[str] = field(default_factory=list)  # controls to restore to auto

    def as_dict(self) -> Dict[str, Dict[str, Any]]:
        return {name: r.as_dict() for name, r in self.results.items()}

    def summary(self) -> str:
        """One line such as 'exposure locked -11, white balance unsupported, ...'."""
        parts = []
        for name, r in self.results.items():
            text = f"{name.replace('_', ' ')} {r.mode}"
            if r.value is not None and r.mode in ("locked", "manual"):
                text += f" {r.value:g}"
            parts.append(text)
        return ", ".join(parts)


def _supported(cap: Any, prop: int) -> bool:
    """OpenCV returns -1 (or 0 for some MSMF properties) for unknown properties."""
    value = cap.get(prop)
    return value is not None and math.isfinite(value) and value != -1


def measure(cap: Any, frames: int, clock: Callable[[], float] = time.perf_counter
            ) -> Optional[_Measurement]:
    """Mean brightness, blue/red ratio and frame rate over ``frames`` frames."""
    bright, blue_red, times = [], [], []
    for _ in range(frames * 3):  # some reads fail right after a property change
        ok, frame = cap.read()
        if not ok or frame is None:
            continue
        times.append(clock())
        small = frame[::4, ::4].astype(np.float32)
        b, g, r = (small[..., i].mean() for i in range(3))
        bright.append(0.114 * b + 0.587 * g + 0.299 * r)
        blue_red.append(b / max(r, 1.0))
        if len(bright) >= frames:
            break
    if not bright:
        return None
    span = times[-1] - times[0]
    fps = (len(times) - 1) / span if len(times) > 1 and span > 0 else math.nan
    return _Measurement(float(np.mean(bright)), float(np.mean(blue_red)), fps)


def _wait(cap: Any, seconds: float, clock: Callable[[], float]) -> None:
    """Reads (and drops) frames for ``seconds`` so a new setting takes effect."""
    end = clock() + seconds
    while clock() < end:
        cap.read()


def _close_enough(value: float, target: float, tolerance: float) -> bool:
    return abs(value - target) <= max(15.0, tolerance * target)


def _lock_exposure(cap: Any, s: ControlSettings, target: _Measurement,
                   clock: Callable[[], float]) -> ControlResult:
    """Steps 2 - 4 of the module docstring. Leaves the camera locked or in auto."""

    def trial(value: float) -> Optional[_Measurement]:
        cap.set(PROP_EXPOSURE, value)
        _wait(cap, s.step_s, clock)
        return measure(cap, s.measure_frames, clock)

    def acceptable(m: Optional[_Measurement]) -> bool:
        if m is None or not _close_enough(m.brightness, target.brightness,
                                          s.brightness_tolerance):
            return False
        return not (math.isfinite(m.fps) and math.isfinite(target.fps)
                    and m.fps < s.min_fps_ratio * target.fps)

    def verified(value: float, detail: str) -> Optional[ControlResult]:
        cap.set(PROP_EXPOSURE, value)
        _wait(cap, s.verify_s, clock)
        m = measure(cap, s.measure_frames * 2, clock)
        if acceptable(m):
            return ControlResult("locked", value, detail)
        return None

    def reject(reason: str) -> ControlResult:
        cap.set(PROP_AUTO_EXPOSURE, AUTO_EXPOSURE_AUTO)
        _wait(cap, s.settle_s, clock)  # let auto-exposure recover before measuring starts
        return ControlResult("rejected", None, reason + "; auto-exposure kept")

    reported = cap.get(PROP_EXPOSURE)
    if not cap.set(PROP_AUTO_EXPOSURE, AUTO_EXPOSURE_MANUAL):
        return ControlResult("unsupported", None, "driver refused manual exposure")

    candidates: List[Tuple[float, _Measurement]] = []
    if _supported(cap, PROP_EXPOSURE):
        m = trial(reported)
        if m is not None:
            candidates.append((reported, m))
            if acceptable(m):
                result = verified(reported, "value reported by auto-exposure")
                if result is not None:
                    return result

    # Bisection on the integer exposure scale: brightness grows with exposure.
    # Exposures longer than one frame at the lowest accepted FPS are skipped.
    lo, hi = EXPOSURE_RANGE
    if math.isfinite(target.fps) and target.fps > 0:
        hi = min(hi, math.floor(math.log2(1.0 / (s.min_fps_ratio * target.fps))))
    while lo <= hi:
        mid = (lo + hi) // 2
        m = trial(mid)
        if m is None:
            break
        candidates.append((float(mid), m))
        if m.brightness < target.brightness:
            lo = mid + 1
        else:
            hi = mid - 1
    if not candidates:
        return reject("no frames while testing manual exposure")
    value, m = min(candidates, key=lambda c: abs(c[1].brightness - target.brightness))
    if acceptable(m):
        result = verified(value, f"found by brightness ({m.brightness:.0f} vs auto "
                                 f"{target.brightness:.0f})")
        if result is not None:
            return result
        final = measure(cap, s.measure_frames, clock) or m
        return reject(f"exposure {value:g} did not hold: brightness {final.brightness:.0f} "
                      f"vs auto {target.brightness:.0f}, {final.fps:.1f} vs "
                      f"{target.fps:.1f} FPS after {s.verify_s:g} s")
    return reject(f"best manual value {value:g} gave brightness {m.brightness:.0f} vs auto "
                  f"{target.brightness:.0f}, {m.fps:.1f} vs {target.fps:.1f} FPS")


def _lock_white_balance(cap: Any, s: ControlSettings, target: _Measurement,
                        clock: Callable[[], float]) -> ControlResult:
    if not _supported(cap, PROP_AUTO_WB) or not _supported(cap, PROP_WB_TEMPERATURE):
        return ControlResult("unsupported", None, "driver has no white balance control")
    reported = cap.get(PROP_WB_TEMPERATURE)
    if not cap.set(PROP_AUTO_WB, 0):
        return ControlResult("unsupported", None, "driver refused manual white balance")
    cap.set(PROP_WB_TEMPERATURE, reported)
    _wait(cap, s.step_s, clock)
    m = measure(cap, s.measure_frames, clock)
    if m is not None and abs(m.blue_red / target.blue_red - 1.0) <= 0.10:
        return ControlResult("locked", reported, "value reported by auto white balance")
    cap.set(PROP_AUTO_WB, 1)
    shift = "" if m is None else f" (blue/red {m.blue_red:.2f} vs {target.blue_red:.2f})"
    return ControlResult("rejected", None, f"colour changed at {reported:g} K{shift}; "
                                           "auto white balance kept")


def _lock_focus(cap: Any, setting: Setting) -> ControlResult:
    if not _supported(cap, PROP_AUTOFOCUS) and not _supported(cap, PROP_FOCUS):
        return ControlResult("unsupported", None, "fixed-focus camera or focus not exposed")
    if not cap.set(PROP_AUTOFOCUS, 0):
        return ControlResult("unsupported", None, "driver refused to turn autofocus off")
    if isinstance(setting, (int, float)):
        cap.set(PROP_FOCUS, float(setting))
        return ControlResult("manual", cap.get(PROP_FOCUS), "")
    return ControlResult("locked", cap.get(PROP_FOCUS), "autofocus off at its last position")


def apply_controls(cap: Any, settings: ControlSettings,
                   clock: Callable[[], float] = time.perf_counter) -> ControlReport:
    """
    Applies ``settings`` to an open capture and checks the result on its frames.

    Takes ``settle_s`` plus about 0.5 - 3 s when exposure has to be searched.

    Returns:
        A ControlReport; ``changed`` lists the controls :func:`restore_auto`
        has to put back.
    """
    report = ControlReport()
    s = settings
    wanted = {"exposure": s.exposure, "white_balance": s.white_balance, "focus": s.focus}
    if all(v == "auto" for v in wanted.values()):
        report.results = {name: ControlResult("auto") for name in wanted}
        return report

    # Start from automatic so the settled values are the camera's own choice.
    if s.exposure != "auto":
        cap.set(PROP_AUTO_EXPOSURE, AUTO_EXPOSURE_AUTO)
    if s.white_balance != "auto" and _supported(cap, PROP_AUTO_WB):
        cap.set(PROP_AUTO_WB, 1)
    _wait(cap, s.settle_s, clock)
    target = measure(cap, s.measure_frames * 2, clock)
    if target is None:
        report.results = {name: ControlResult("rejected", None, "no frames") for name in wanted}
        return report

    # A lock measured on a black image (lens cap on, camera facing a surface)
    # would be wrong as soon as the camera sees the scene: keep auto instead.
    too_dark = target.brightness < MIN_LOCK_BRIGHTNESS
    dark_reason = (f"image too dark to lock (mean {target.brightness:.0f}, lens covered?); "
                   "automatic kept")

    # Exposure
    if s.exposure == "auto":
        report.results["exposure"] = ControlResult("auto")
    elif s.exposure == "lock" and too_dark:
        report.results["exposure"] = ControlResult("rejected", None, dark_reason)
    elif s.exposure == "lock":
        report.results["exposure"] = _lock_exposure(cap, s, target, clock)
    else:
        ok = cap.set(PROP_AUTO_EXPOSURE, AUTO_EXPOSURE_MANUAL) and \
            cap.set(PROP_EXPOSURE, float(s.exposure))
        report.results["exposure"] = ControlResult(
            "manual" if ok else "unsupported", float(s.exposure) if ok else None,
            "" if ok else "driver refused manual exposure")
    if report.results["exposure"].mode in ("locked", "manual"):
        report.changed.append("exposure")

    # White balance (measured after the exposure is fixed)
    if s.white_balance == "auto":
        report.results["white_balance"] = ControlResult("auto")
    elif s.white_balance == "lock" and too_dark and _supported(cap, PROP_AUTO_WB):
        report.results["white_balance"] = ControlResult("rejected", None, dark_reason)
    elif s.white_balance == "lock":
        report.results["white_balance"] = _lock_white_balance(cap, s, target, clock)
    else:
        ok = cap.set(PROP_AUTO_WB, 0) and cap.set(PROP_WB_TEMPERATURE, float(s.white_balance))
        report.results["white_balance"] = ControlResult(
            "manual" if ok else "unsupported", float(s.white_balance) if ok else None,
            "" if ok else "driver refused manual white balance")
    if report.results["white_balance"].mode in ("locked", "manual"):
        report.changed.append("white_balance")

    # Focus
    if s.focus == "auto":
        report.results["focus"] = ControlResult("auto")
    else:
        report.results["focus"] = _lock_focus(cap, s.focus)
    if report.results["focus"].mode in ("locked", "manual"):
        report.changed.append("focus")
    return report


def restore_auto(cap: Any, report: Optional[ControlReport]) -> None:
    """Turns the controls this module changed back to automatic."""
    if report is None:
        return
    if "exposure" in report.changed:
        cap.set(PROP_AUTO_EXPOSURE, AUTO_EXPOSURE_AUTO)
    if "white_balance" in report.changed:
        cap.set(PROP_AUTO_WB, 1)
    if "focus" in report.changed:
        cap.set(PROP_AUTOFOCUS, 1)
    report.changed.clear()


def parse_setting(text: str) -> Setting:
    """CLI helper: 'auto' / 'lock' stay strings, anything else must be a number."""
    value = text.strip().lower()
    if value in ("auto", "lock"):
        return value
    try:
        return float(value)
    except ValueError as exc:
        raise ValueError(f"expected 'auto', 'lock' or a number, got '{text}'") from exc
