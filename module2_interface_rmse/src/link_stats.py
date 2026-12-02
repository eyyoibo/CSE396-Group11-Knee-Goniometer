"""
Link Statistics — Telemetry Stream Health for Module 1 Testing

Tracks what matters when bench-testing the ESP32 firmware and its Bluetooth
link: actual packet rate (target 50 Hz), lost packets (gaps in the sequence
number), device restarts (sequence number jumping back), and the spacing of
the device timestamps (should be 20 ms with little jitter).

Pure Python, no Qt, so it is unit-tested without a display.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

from collections import deque
from typing import Deque, Dict, Optional

SEQ_MOD = 1 << 32


class LinkStats:
    """Rolling and cumulative health metrics of the telemetry stream."""

    def __init__(self, rate_window_s: float = 2.0, dt_window: int = 100) -> None:
        self.rate_window_s = rate_window_s
        self._arrivals: Deque[float] = deque()
        self._device_dt: Deque[int] = deque(maxlen=dt_window)
        self.reset()

    def reset(self) -> None:
        self._arrivals.clear()
        self._device_dt.clear()
        self.received = 0
        self.lost = 0
        self.restarts = 0
        self.last_seq: Optional[int] = None
        self.last_device_ms: Optional[int] = None
        self.last_host_time: Optional[float] = None

    def update(self, seq: int, device_ms: int, host_time: float) -> None:
        """
        Registers one valid packet.

        Args:
            seq: Packet sequence number (uint32, wraps).
            device_ms: ESP32 timestamp in milliseconds (uint32, wraps).
            host_time: Arrival time on the PC (seconds, monotonic).
        """
        if self.last_seq is not None:
            gap = (seq - self.last_seq) % SEQ_MOD
            if gap == 0 or gap > SEQ_MOD // 2:
                # Sequence went backwards: the ESP32 rebooted.
                self.restarts += 1
                self._device_dt.clear()
            elif gap > 1:
                self.lost += gap - 1
            if 0 < gap <= SEQ_MOD // 2 and self.last_device_ms is not None:
                dt = (device_ms - self.last_device_ms) % SEQ_MOD
                # Per-packet spacing only (a pause or loss would distort it).
                if gap == 1 and dt < 10_000:
                    self._device_dt.append(dt)

        self.last_seq = seq
        self.last_device_ms = device_ms
        self.last_host_time = host_time
        self.received += 1
        self._arrivals.append(host_time)
        while self._arrivals and host_time - self._arrivals[0] > self.rate_window_s:
            self._arrivals.popleft()

    def rate_hz(self, now: Optional[float] = None) -> float:
        """Packets per second over the last ``rate_window_s`` seconds."""
        if now is not None:
            while self._arrivals and now - self._arrivals[0] > self.rate_window_s:
                self._arrivals.popleft()
        if len(self._arrivals) < 2:
            return 0.0
        span = self._arrivals[-1] - self._arrivals[0]
        return (len(self._arrivals) - 1) / span if span > 0 else 0.0

    def loss_percent(self) -> float:
        total = self.received + self.lost
        return 100.0 * self.lost / total if total else 0.0

    def seconds_since_last(self, now: float) -> Optional[float]:
        return None if self.last_host_time is None else now - self.last_host_time

    def snapshot(self, now: float) -> Dict[str, Optional[float]]:
        dts = list(self._device_dt)
        return {
            "rate_hz": self.rate_hz(now),
            "received": self.received,
            "lost": self.lost,
            "loss_percent": self.loss_percent(),
            "restarts": self.restarts,
            "device_dt_mean_ms": sum(dts) / len(dts) if dts else None,
            "device_dt_max_ms": max(dts) if dts else None,
            "last_seq": self.last_seq,
            "age_s": self.seconds_since_last(now),
        }
