"""
Landmark Filter — One Euro Smoothing of Pose Landmarks and Visibility Hysteresis

MediaPipe's landmarks move by a pixel or two from frame to frame even when the
leg is still, and the knee angle inherits that jitter (0.76 deg RMS while
standing still in the baseline of issue #74). Filtering the landmark
positions before the angle is computed removes most of it; a low-pass filter
on the angle afterwards cannot tell jitter from movement as well, because it
no longer sees how fast each point moves.

One Euro filter (Casiez, Roussel and Vogel, CHI 2012), per coordinate::

    alpha(fc, dt) = 1 / (1 + tau / dt),   tau = 1 / (2 * pi * fc)
    dx_hat  = dx_hat + alpha(d_cutoff, dt) * ((x - x_hat_prev) / dt - dx_hat)
    fc      = min_cutoff + beta * |dx_hat|
    x_hat   = x_hat + alpha(fc, dt) * (x - x_hat)

It is an exponential smoother whose cutoff rises with the speed of the
point: still points get the low ``min_cutoff`` (strong smoothing), moving
points a high cutoff (little lag). ``dt`` is the real time between frames,
so the result does not depend on the frame rate.

Visibility hysteresis: a single visibility threshold makes a joint flicker
between valid and invalid when its score hovers around it. With hysteresis a
joint becomes valid above ``enter`` (0.6) and invalid only below ``exit``
(0.4).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
from types import SimpleNamespace
from typing import Any, Dict, Iterable, List, Optional, Sequence

# Defaults tuned on the baseline recordings (module README, issue #77).
DEFAULT_MIN_CUTOFF_HZ = 1.0
DEFAULT_BETA = 2.0
DEFAULT_D_CUTOFF_HZ = 1.0
# A gap longer than this (no person, dropped frames) restarts the filters, so
# an old position is not blended into a new one.
DEFAULT_RESET_GAP_S = 0.5

# One Euro filter on the displayed knee angle (deg), after the landmark
# filter. While the leg is still the angle wanders slowly (about 1.7 deg per
# second with the landmark filter alone); a 0.2 Hz cutoff calms that and the
# speed term opens the filter as soon as the knee moves. The speed (deg/s)
# is smoothed at 0.3 Hz so jitter alone does not open it. Chosen on the
# baseline recordings (module README).
ANGLE_MIN_CUTOFF_HZ = 0.2
ANGLE_BETA = 0.05
ANGLE_D_CUTOFF_HZ = 0.3


def _alpha(cutoff_hz: float, dt: float) -> float:
    tau = 1.0 / (2.0 * math.pi * cutoff_hz)
    return 1.0 / (1.0 + tau / dt)


class OneEuroFilter:
    """One Euro filter for one scalar signal with real timestamps (seconds)."""

    def __init__(self, min_cutoff_hz: float = DEFAULT_MIN_CUTOFF_HZ,
                 beta: float = DEFAULT_BETA,
                 d_cutoff_hz: float = DEFAULT_D_CUTOFF_HZ) -> None:
        if min_cutoff_hz <= 0 or d_cutoff_hz <= 0 or beta < 0:
            raise ValueError("cutoffs must be > 0 and beta >= 0")
        self.min_cutoff_hz = min_cutoff_hz
        self.beta = beta
        self.d_cutoff_hz = d_cutoff_hz
        self.reset()

    def reset(self) -> None:
        """Forgets the state; the next sample is passed through unchanged."""
        self._x: Optional[float] = None
        self._dx = 0.0
        self._t: Optional[float] = None

    def update(self, value: float, t: float) -> float:
        """
        Filters one sample taken at time ``t`` (s). NaN is passed through and
        leaves the state alone; a non-increasing ``t`` returns the last output.
        """
        if not math.isfinite(value):
            return value
        if self._x is None or self._t is None:
            self._x, self._t, self._dx = value, t, 0.0
            return value
        dt = t - self._t
        if dt <= 0:
            return self._x
        dx = (value - self._x) / dt
        self._dx += _alpha(self.d_cutoff_hz, dt) * (dx - self._dx)
        cutoff = self.min_cutoff_hz + self.beta * abs(self._dx)
        self._x += _alpha(cutoff, dt) * (value - self._x)
        self._t = t
        return self._x


class LandmarkSmoother:
    """
    One Euro filters on x, y and z of every landmark of a pose.

    Input and output are sequences of objects with ``x``, ``y``, ``z`` and
    ``visibility`` (MediaPipe landmarks or the same shape); the output is a
    new list of SimpleNamespace objects, the input is not changed. Visibility
    is passed through: it is a confidence, not a position.

    ``beta`` acts on the speed in normalized image units per second (1.0 =
    one frame width per second). x and y are smoothed in their own normalized
    units, so with a non-square frame the same pixel speed gives a slightly
    different cutoff on the two axes; at 4:3 this does not matter.
    """

    def __init__(self, min_cutoff_hz: float = DEFAULT_MIN_CUTOFF_HZ,
                 beta: float = DEFAULT_BETA, d_cutoff_hz: float = DEFAULT_D_CUTOFF_HZ,
                 reset_gap_s: float = DEFAULT_RESET_GAP_S) -> None:
        self.min_cutoff_hz = min_cutoff_hz
        self.beta = beta
        self.d_cutoff_hz = d_cutoff_hz
        self.reset_gap_s = reset_gap_s
        self._filters: List[List[OneEuroFilter]] = []
        self._last_t: Optional[float] = None

    def reset(self) -> None:
        """Restarts every filter (e.g. a new person or a new camera)."""
        self._filters = []
        self._last_t = None

    def _ensure(self, count: int) -> None:
        if len(self._filters) != count:
            self._filters = [[OneEuroFilter(self.min_cutoff_hz, self.beta, self.d_cutoff_hz)
                              for _ in range(3)] for _ in range(count)]

    def update(self, landmarks: Optional[Sequence[Any]], t: float) -> Optional[List[Any]]:
        """
        Smooths one frame's landmarks taken at time ``t`` (s).

        Returns:
            The smoothed landmarks, or None if ``landmarks`` is None (no
            person); a gap longer than ``reset_gap_s`` restarts the filters.
        """
        if landmarks is None:
            return None
        if self._last_t is not None and t - self._last_t > self.reset_gap_s:
            self.reset()
        self._last_t = t
        self._ensure(len(landmarks))
        out = []
        for point, (fx, fy, fz) in zip(landmarks, self._filters):
            z = float(getattr(point, "z", 0.0) or 0.0)
            out.append(SimpleNamespace(
                x=fx.update(float(point.x), t),
                y=fy.update(float(point.y), t),
                z=fz.update(z, t),
                visibility=float(getattr(point, "visibility", 0.0) or 0.0),
            ))
        return out


class SteadyReadout:
    """
    A whole-degree number for the screen that changes only when the angle has
    really moved.

    A number with a decimal changes on every frame even when the leg is
    still. This shows whole degrees and moves to a new value only when the
    angle is at least ``threshold`` away from the one shown, so a value
    hovering around 12.5 does not flicker between 12 and 13. The plots and
    the CSV keep the unrounded angle.
    """

    def __init__(self, threshold: float = 0.8) -> None:
        self.threshold = threshold
        self.shown = float("nan")

    def update(self, value: float) -> float:
        """The number to show for ``value`` (NaN stays NaN)."""
        if not math.isfinite(value):
            self.shown = float("nan")
        elif not math.isfinite(self.shown) or abs(value - self.shown) >= self.threshold:
            self.shown = float(round(value))
        return self.shown


class VisibilityGate:
    """
    Valid / invalid decision with hysteresis for named groups of landmarks.

    A group (e.g. "left knee" = hip, knee and ankle of the left leg) becomes
    valid when the lowest visibility in it reaches ``enter`` and stays valid
    until it falls below ``exit``.
    """

    def __init__(self, enter: float = 0.6, exit: float = 0.4) -> None:
        if not 0.0 <= exit <= enter <= 1.0:
            raise ValueError("need 0 <= exit <= enter <= 1")
        self.enter = enter
        self.exit = exit
        self._valid: Dict[str, bool] = {}

    def update(self, key: str, visibilities: Iterable[float]) -> bool:
        """New decision for group ``key`` from this frame's visibility scores."""
        lowest = min(visibilities, default=0.0)
        threshold = self.exit if self._valid.get(key, False) else self.enter
        self._valid[key] = lowest >= threshold
        return self._valid[key]

    def reset(self, key: Optional[str] = None) -> None:
        """Forgets one group (or all): its next frame needs ``enter`` again."""
        if key is None:
            self._valid.clear()
        else:
            self._valid.pop(key, None)
