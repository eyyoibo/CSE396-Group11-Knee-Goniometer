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

No Qt, so it is unit-tested without a display. The work is done by libkg
(core/src/comparison.c); this module only converts between Python and C types and
keeps the pairs of the whole session (see shared/libkg.py).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
import math
from typing import Dict, List, Optional, Tuple

import numpy as np

from shared import libkg

from .analysis_engine import Agreement, agreement
from .kg_types import SIDE_NONE, SIDES

NAN = float("nan")

_HISTORY_CAPACITY = 4096  # KG_HISTORY_CAPACITY
_OFFSET_CAPACITY = 500  # KG_HISTORY_OFFSET_CAPACITY
_PAIRER_CAPACITY = 256  # KG_PAIRER_CAPACITY
_WINDOW_CAPACITY = 2048  # KG_WINDOW_CAPACITY


class _Sample(ctypes.Structure):
    """kg_encoder_sample_t"""
    _fields_ = [("t", ctypes.c_double), ("angle", ctypes.c_double * 2)]


class _History(ctypes.Structure):
    """kg_encoder_history_t"""
    _fields_ = [("keep_s", ctypes.c_double), ("max_gap_s", ctypes.c_double),
                ("offset_window", ctypes.c_size_t), ("primed", ctypes.c_bool),
                ("last_device_ms", ctypes.c_uint32), ("device_base_s", ctypes.c_double),
                ("offset_count", ctypes.c_size_t), ("offset_next", ctypes.c_size_t),
                ("start", ctypes.c_size_t), ("count", ctypes.c_size_t),
                ("offset", ctypes.c_double * _OFFSET_CAPACITY),
                ("sample", _Sample * _HISTORY_CAPACITY)]


class _Pair(ctypes.Structure):
    """kg_angle_pair_t"""
    _fields_ = [("t", ctypes.c_double), ("side", ctypes.c_int), ("encoder", ctypes.c_double),
                ("camera", ctypes.c_double)]


class _Pairer(ctypes.Structure):
    """kg_camera_pairer_t"""
    _fields_ = [("max_wait_s", ctypes.c_double), ("start", ctypes.c_size_t),
                ("count", ctypes.c_size_t), ("waiting", _Pair * _PAIRER_CAPACITY)]


class _Window(ctypes.Structure):
    """kg_comparison_window_t"""
    _fields_ = [("window_s", ctypes.c_double), ("start", ctypes.c_size_t),
                ("count", ctypes.c_size_t), ("t", ctypes.c_double * _WINDOW_CAPACITY),
                ("encoder", ctypes.c_double * _WINDOW_CAPACITY),
                ("camera", ctypes.c_double * _WINDOW_CAPACITY)]


_P = ctypes.POINTER
_double = ctypes.c_double
_history_init = libkg.function("kg_encoder_history_init", None, _P(_History))
_history_reset = libkg.function("kg_encoder_history_reset", None, _P(_History))
_history_add = libkg.function("kg_encoder_history_add", _double, _P(_History), _double,
                              ctypes.c_uint32, _double, _double)
_history_value_at = libkg.function("kg_encoder_history_value_at", _double, _P(_History), _double,
                                   ctypes.c_int)
_history_latest = libkg.function("kg_encoder_history_latest", _double, _P(_History))
_pairer_init = libkg.function("kg_camera_pairer_init", None, _P(_Pairer), _double)
_pairer_push = libkg.function("kg_camera_pairer_push", ctypes.c_bool, _P(_Pairer), _double,
                              ctypes.c_int, _double)
_pairer_next = libkg.function("kg_camera_pairer_next", ctypes.c_bool, _P(_Pairer), _P(_History),
                              _double, _P(_Pair))
_window_init = libkg.function("kg_comparison_window_init", None, _P(_Window), _double)
_window_add = libkg.function("kg_comparison_window_add", None, _P(_Window), _double, _double,
                             _double)
_window_stats = libkg.function("kg_comparison_window_stats", _double, _P(_Window),
                               _P(Agreement))


class EncoderHistory:
    """Recent encoder angles on the PC clock, with interpolation."""

    def __init__(self, keep_s: float = 15.0, offset_window: int = 500,
                 max_gap_s: float = 0.06) -> None:
        if not 1 <= offset_window <= _OFFSET_CAPACITY:
            raise ValueError(f"offset_window must be 1 to {_OFFSET_CAPACITY}")
        self._history = _History()
        _history_init(self._history)
        self._history.keep_s = keep_s
        self._history.max_gap_s = max_gap_s
        self._history.offset_window = offset_window

    def reset(self) -> None:
        _history_reset(self._history)

    def add(self, host_time: float, device_ms: int, left: float, right: float) -> float:
        """
        Stores one packet. Returns its estimated measurement time on the PC
        clock (seconds, same clock as ``time.perf_counter()``).
        """
        return _history_add(self._history, host_time, device_ms, left, right)

    def value_at(self, t: float, side: str) -> float:
        """
        Encoder angle of ``side`` ('left' / 'right') at PC time ``t``,
        linearly interpolated; NaN if ``t`` is outside the stored range or
        the surrounding packets are more than ``max_gap_s`` apart.
        """
        return _history_value_at(self._history, t, SIDES.get(side, SIDE_NONE))

    @property
    def latest_time(self) -> Optional[float]:
        latest = _history_latest(self._history)
        return None if math.isnan(latest) else latest


class LiveComparison:
    """Sliding-window and session statistics of camera minus encoder."""

    def __init__(self, window_s: float = 5.0) -> None:
        self._window = _Window()
        self._window_s = window_s
        self.reset()

    def reset(self) -> None:
        _window_init(self._window, self._window_s)
        self._session_enc: List[float] = []
        self._session_cam: List[float] = []
        self.session_samples = 0

    def add(self, t: float, side: str, encoder_deg: float, camera_deg: float) -> float:
        """
        Adds one paired sample (either value may be NaN). Returns the
        difference camera - encoder, or NaN.
        """
        _window_add(self._window, t, encoder_deg, camera_deg)
        self.session_samples += 1
        if math.isfinite(encoder_deg) and math.isfinite(camera_deg):
            self._session_enc.append(encoder_deg)
            self._session_cam.append(camera_deg)
            return camera_deg - encoder_deg
        return NAN

    def window_stats(self) -> Dict[str, float]:
        """MAE, RMSE, bias, valid count and valid fraction over the window."""
        result = Agreement()
        valid_fraction = _window_stats(self._window, result)
        return {"n": result.n, "valid_fraction": valid_fraction, "mae": result.mae,
                "rmse": result.rmse, "bias": result.bias}

    def session_stats(self) -> Dict[str, float]:
        """
        Whole-session agreement: Bland–Altman bias, SD and 95 % limits of
        agreement, MAE, RMSE, and the peak discrepancy at maximum flexion
        (``peak_flexion`` / ``peak_discrepancy`` / ``peak_abs_discrepancy``,
        issue_08).
        """
        result = agreement(self._session_enc, self._session_cam)
        return {name: getattr(result, name) for name, _ in Agreement._fields_}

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
        self._pairer = _Pairer()
        self._max_wait_s = max_wait_s
        self.reset()

    def reset(self) -> None:
        _pairer_init(self._pairer, self._max_wait_s)

    def push(self, t: float, side: str, camera_deg: float) -> None:
        """Queues one camera sample (PC measurement time, leg, knee angle)."""
        _pairer_push(self._pairer, t, SIDES.get(side, SIDE_NONE), camera_deg)

    def process(self, now: float) -> List[Tuple[float, float]]:
        """
        Pairs all queued samples that can be paired now.

        Returns:
            [(t, camera - encoder)] for each processed sample (NaN if the
            encoder value was unavailable), in time order.
        """
        out: List[Tuple[float, float]] = []
        pair = _Pair()
        while _pairer_next(self._pairer, self.history._history, now, pair):
            side = "left" if pair.side == SIDES["left"] else "right"
            out.append((pair.t, self.comparison.add(pair.t, side, pair.encoder, pair.camera)))
        return out
