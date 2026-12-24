"""
Link Statistics — Telemetry Stream Health for Module 1 Testing

Tracks what matters when bench-testing the ESP32 firmware and its Bluetooth
link: actual packet rate (target 50 Hz), lost packets (gaps in the sequence
number), device restarts (sequence number jumping back), and the spacing of
the device timestamps (should be 20 ms with little jitter).

No Qt, so it is unit-tested without a display. The work is done by libkg
(core/src/link_stats.c, see shared/libkg.py).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
import math
from typing import Dict, Optional

from shared import libkg

_ARRIVAL_CAPACITY = 1024  # KG_LINK_ARRIVAL_CAPACITY
_SPACING_CAPACITY = 100  # KG_LINK_SPACING_CAPACITY


class _Stats(ctypes.Structure):
    """kg_link_stats_t"""
    _fields_ = [("rate_window_s", ctypes.c_double), ("spacing_window", ctypes.c_size_t),
                ("received", ctypes.c_uint64), ("lost", ctypes.c_uint64),
                ("restarts", ctypes.c_uint64), ("primed", ctypes.c_bool),
                ("last_seq", ctypes.c_uint32), ("last_device_ms", ctypes.c_uint32),
                ("last_host_time", ctypes.c_double), ("arrival_start", ctypes.c_size_t),
                ("arrival_count", ctypes.c_size_t), ("spacing_next", ctypes.c_size_t),
                ("spacing_count", ctypes.c_size_t),
                ("arrival", ctypes.c_double * _ARRIVAL_CAPACITY),
                ("spacing_ms", ctypes.c_uint32 * _SPACING_CAPACITY)]


class _Snapshot(ctypes.Structure):
    """kg_link_snapshot_t"""
    _fields_ = [("rate_hz", ctypes.c_double), ("received", ctypes.c_uint64),
                ("lost", ctypes.c_uint64), ("loss_percent", ctypes.c_double),
                ("restarts", ctypes.c_uint64), ("spacing_mean_ms", ctypes.c_double),
                ("spacing_max_ms", ctypes.c_double), ("age_s", ctypes.c_double)]


_P = ctypes.POINTER
_init = libkg.function("kg_link_stats_init", None, _P(_Stats))
_reset = libkg.function("kg_link_stats_reset", None, _P(_Stats))
_update = libkg.function("kg_link_stats_update", None, _P(_Stats), ctypes.c_uint32,
                         ctypes.c_uint32, ctypes.c_double)
_rate_hz = libkg.function("kg_link_stats_rate_hz", ctypes.c_double, _P(_Stats), ctypes.c_double)
_snapshot = libkg.function("kg_link_stats_snapshot", None, _P(_Stats), ctypes.c_double,
                           _P(_Snapshot))


def _or_none(value: float) -> Optional[float]:
    return None if math.isnan(value) else value


class LinkStats:
    """Rolling and cumulative health metrics of the telemetry stream."""

    def __init__(self, rate_window_s: float = 2.0, dt_window: int = 100) -> None:
        if not 1 <= dt_window <= _SPACING_CAPACITY:
            raise ValueError(f"dt_window must be 1 to {_SPACING_CAPACITY}")
        self._stats = _Stats()
        _init(self._stats)
        self._stats.rate_window_s = rate_window_s
        self._stats.spacing_window = dt_window

    def reset(self) -> None:
        _reset(self._stats)

    @property
    def received(self) -> int:
        return self._stats.received

    @property
    def lost(self) -> int:
        return self._stats.lost

    @property
    def restarts(self) -> int:
        return self._stats.restarts

    @property
    def last_seq(self) -> Optional[int]:
        return self._stats.last_seq if self._stats.primed else None

    def update(self, seq: int, device_ms: int, host_time: float) -> None:
        """
        Registers one valid packet.

        Args:
            seq: Packet sequence number (uint32, wraps).
            device_ms: ESP32 timestamp in milliseconds (uint32, wraps).
            host_time: Arrival time on the PC (seconds, monotonic).
        """
        _update(self._stats, seq, device_ms, host_time)

    def rate_hz(self, now: Optional[float] = None) -> float:
        """Packets per second over the last ``rate_window_s`` seconds."""
        return _rate_hz(self._stats, self._stats.last_host_time if now is None else now)

    def loss_percent(self) -> float:
        return self._raw_snapshot(self._stats.last_host_time).loss_percent

    def seconds_since_last(self, now: float) -> Optional[float]:
        return _or_none(self._raw_snapshot(now).age_s)

    def _raw_snapshot(self, now: float) -> _Snapshot:
        raw = _Snapshot()
        _snapshot(self._stats, now, raw)
        return raw

    def snapshot(self, now: float) -> Dict[str, Optional[float]]:
        s = self._raw_snapshot(now)
        return {
            "rate_hz": s.rate_hz,
            "received": s.received,
            "lost": s.lost,
            "loss_percent": s.loss_percent,
            "restarts": s.restarts,
            "device_dt_mean_ms": _or_none(s.spacing_mean_ms),
            "device_dt_max_ms": _or_none(s.spacing_max_ms),
            "last_seq": self.last_seq,
            "age_s": _or_none(s.age_s),
        }
