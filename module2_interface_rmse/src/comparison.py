"""
Live Encoder–Camera Comparison

Pairs every camera knee-angle sample with the encoder angle of the same leg
at the same moment and keeps sliding-window and whole-session agreement
statistics (MAE, RMSE, bias, Bland–Altman limits of agreement).

Timing:
* Encoder packets carry the ESP32 timestamp. Bluetooth adds a variable delay,
  so the arrival time on the PC is jittery. ``EncoderHistory`` maps device
  timestamps onto the PC clock with the smallest observed arrival delay
  (the packets that arrived fastest), which removes most of that jitter.
* Camera samples use the PC time at which the frame was read. Pose estimation
  time does not matter because the timestamp is taken before it. An optional
  ``camera_latency_s`` shifts camera samples earlier to compensate for the
  camera's own exposure / USB delay.
* The encoder angle at the camera time is linearly interpolated between the
  two neighbouring 50 Hz packets.

Pure Python + NumPy, no Qt, so it is unit-tested without a display.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import bisect
import math
from collections import deque
from typing import Deque, Dict, List, Optional, Tuple

import numpy as np

from .analysis_engine import AnalysisEngine

NAN = float("nan")
SEQ_MOD = 1 << 32


class EncoderHistory:
    """Recent encoder angles on the PC clock, with interpolation."""

    def __init__(self, keep_s: float = 15.0, offset_window: int = 500,
                 max_gap_s: float = 0.06) -> None:
        self.keep_s = keep_s
        self.max_gap_s = max_gap_s
        self._t: List[float] = []
        self._left: List[float] = []
        self._right: List[float] = []
        self._offsets: Deque[float] = deque(maxlen=offset_window)
        self._last_device_ms: Optional[int] = None
        self._device_base_s = 0.0  # unwraps the uint32 millisecond counter

    def reset(self) -> None:
        self._t.clear()
        self._left.clear()
        self._right.clear()
        self._offsets.clear()
        self._last_device_ms = None
        self._device_base_s = 0.0

    def add(self, host_time: float, device_ms: int, left: float, right: float) -> float:
        """
        Stores one packet. Returns its estimated measurement time on the PC
        clock (seconds, same clock as ``time.perf_counter()``).
        """
        if self._last_device_ms is not None:
            step = (device_ms - self._last_device_ms) % SEQ_MOD
            if step > SEQ_MOD // 2:
                # Timestamp went backwards: the ESP32 restarted.
                self.reset()
            elif device_ms < self._last_device_ms:
                self._device_base_s += SEQ_MOD / 1000.0  # uint32 wrap
        self._last_device_ms = device_ms
        device_s = self._device_base_s + device_ms / 1000.0

        self._offsets.append(host_time - device_s)
        t = device_s + min(self._offsets)

        if self._t and t <= self._t[-1]:
            t = self._t[-1] + 1e-6
        self._t.append(t)
        self._left.append(left)
        self._right.append(right)
        while self._t and self._t[-1] - self._t[0] > self.keep_s:
            del self._t[0], self._left[0], self._right[0]
        return t

    def value_at(self, t: float, side: str) -> float:
        """
        Encoder angle of ``side`` ('left' / 'right') at PC time ``t``,
        linearly interpolated; NaN if ``t`` is outside the stored range or
        the surrounding packets are more than ``max_gap_s`` apart.
        """
        values = self._left if side == "left" else self._right
        i = bisect.bisect_left(self._t, t)
        if i < len(self._t) and abs(self._t[i] - t) < 1e-9:
            return values[i]
        if i == 0 or i >= len(self._t):
            return NAN
        t0, t1 = self._t[i - 1], self._t[i]
        if t1 - t0 > self.max_gap_s:
            return NAN
        w = (t - t0) / (t1 - t0)
        return values[i - 1] + w * (values[i] - values[i - 1])

    @property
    def latest_time(self) -> Optional[float]:
        return self._t[-1] if self._t else None


class LiveComparison:
    """Sliding-window and session statistics of camera minus encoder."""

    def __init__(self, window_s: float = 5.0) -> None:
        self.window_s = window_s
        self._engine = AnalysisEngine(window_seconds=10_000.0)  # we pre-window
        self._recent: Deque[Tuple[float, str, float, float]] = deque()
        self._session_enc: List[float] = []
        self._session_cam: List[float] = []
        self.session_samples = 0

    def reset(self) -> None:
        self._recent.clear()
        self._session_enc.clear()
        self._session_cam.clear()
        self.session_samples = 0

    def add(self, t: float, side: str, encoder_deg: float, camera_deg: float) -> float:
        """
        Adds one paired sample (either value may be NaN). Returns the
        difference camera - encoder, or NaN.
        """
        self._recent.append((t, side, encoder_deg, camera_deg))
        while self._recent and t - self._recent[0][0] > self.window_s:
            self._recent.popleft()
        self.session_samples += 1
        if math.isfinite(encoder_deg) and math.isfinite(camera_deg):
            self._session_enc.append(encoder_deg)
            self._session_cam.append(camera_deg)
            return camera_deg - encoder_deg
        return NAN

    def window_stats(self) -> Dict[str, float]:
        """MAE, RMSE, bias, valid count and valid fraction over the window."""
        if not self._recent:
            return {"n": 0, "valid_fraction": 0.0, "mae": NAN, "rmse": NAN, "bias": NAN}
        enc = np.array([r[2] for r in self._recent], dtype=float)
        cam = np.array([r[3] for r in self._recent], dtype=float)
        valid = np.isfinite(enc) & np.isfinite(cam)
        n = int(valid.sum())
        if n == 0:
            return {"n": 0, "valid_fraction": 0.0, "mae": NAN, "rmse": NAN, "bias": NAN}
        return {
            "n": n,
            "valid_fraction": n / len(self._recent),
            "mae": self._engine.compute_sliding_mae(enc, cam),
            "rmse": self._engine.compute_sliding_rmse(enc, cam),
            "bias": float(np.mean(cam[valid] - enc[valid])),
        }

    def session_stats(self) -> Dict[str, float]:
        """
        Whole-session agreement: Bland–Altman bias, SD and 95 % limits of
        agreement, MAE, RMSE, and the peak discrepancy at maximum flexion
        (``peak_flexion`` / ``peak_discrepancy`` / ``peak_abs_discrepancy``,
        issue_08).
        """
        n = len(self._session_enc)
        if n == 0:
            return {"n": 0, "bias": NAN, "sd": NAN, "upper_loa": NAN, "lower_loa": NAN,
                    "mae": NAN, "rmse": NAN, "peak_flexion": NAN,
                    "peak_discrepancy": NAN, "peak_abs_discrepancy": NAN}
        enc = np.asarray(self._session_enc)
        cam = np.asarray(self._session_cam)
        ba = self._engine.compute_bland_altman(enc, cam)
        peak = self._engine.compute_peak_discrepancy(enc, cam)
        diff = cam - enc
        return {
            "n": n,
            **ba,
            "mae": float(np.mean(np.abs(diff))),
            "rmse": float(np.sqrt(np.mean(diff ** 2))),
            "peak_flexion": peak["peak_flexion"],
            "peak_discrepancy": peak["discrepancy"],
            "peak_abs_discrepancy": peak["abs_discrepancy"],
        }

    def session_arrays(self) -> Tuple[np.ndarray, np.ndarray]:
        """(encoder, camera) arrays of all valid pairs, for a Bland–Altman plot."""
        return np.asarray(self._session_enc), np.asarray(self._session_cam)


class CameraPairer:
    """
    Holds camera samples until the encoder history covers their time.

    A camera frame usually arrives before the encoder packet measured at the
    same moment (Bluetooth delay), so pairing immediately would find no
    encoder data after the frame and fail. ``process()`` pairs every queued
    sample whose time is now inside the encoder history; samples that are
    still not covered after ``max_wait_s`` are recorded as unpaired (NaN).
    """

    def __init__(self, history: EncoderHistory, comparison: LiveComparison,
                 max_wait_s: float = 0.5) -> None:
        self.history = history
        self.comparison = comparison
        self.max_wait_s = max_wait_s
        self._queue: Deque[Tuple[float, str, float]] = deque()

    def reset(self) -> None:
        self._queue.clear()

    def push(self, t: float, side: str, camera_deg: float) -> None:
        """Queues one camera sample (PC measurement time, leg, knee angle)."""
        if side in ("left", "right"):
            self._queue.append((t, side, camera_deg))

    def process(self, now: float) -> List[Tuple[float, float]]:
        """
        Pairs all queued samples that can be paired now.

        Returns:
            [(t, camera - encoder)] for each processed sample (NaN if the
            encoder value was unavailable), in time order.
        """
        out: List[Tuple[float, float]] = []
        latest = self.history.latest_time
        while self._queue:
            t, side, cam = self._queue[0]
            covered = latest is not None and t <= latest
            if not covered and now - t < self.max_wait_s:
                break
            self._queue.popleft()
            enc = self.history.value_at(t, side) if covered else NAN
            out.append((t, self.comparison.add(t, side, enc, cam)))
        return out
