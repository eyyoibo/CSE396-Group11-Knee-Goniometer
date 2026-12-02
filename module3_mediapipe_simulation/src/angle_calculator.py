"""
Angle Calculator Module — Vector Trigonometry & Signal Filtering

Calculates knee flexion-extension angles from 2D joint coordinates
using vector dot products, applies digital Butterworth low-pass filtering,
and performs linear temporal interpolation onto hardware timestamps.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
from typing import Optional, Tuple

import numpy as np


class AngleCalculator:
    """
    Vector trigonometry, signal filtering, and timestamp interpolation.
    """

    def compute_angle(
        self,
        hip_point: Tuple[float, float],
        knee_point: Tuple[float, float],
        ankle_point: Tuple[float, float],
    ) -> float:
        """
        Calculates 2D knee flexion angle using vector dot product:
            u = P_hip - P_knee
            v = P_ankle - P_knee
            cos(alpha) = clip( (u . v) / (|u| * |v|), -1.0, 1.0 )
            theta_cam = 180.0 - arccos(cos(alpha))

        Args:
            hip_point: (x, y) 2D pixel coordinates of the hip.
            knee_point: (x, y) 2D pixel coordinates of the knee.
            ankle_point: (x, y) 2D pixel coordinates of the ankle.

        Returns:
            Knee flexion angle in degrees (0.0 to 180.0 range), or NaN if a
            segment has zero length (two landmarks on the same pixel). NaN is
            used instead of 0.0 so that a degenerate frame is never mistaken
            for a fully extended knee.
        """
        # Thigh and shank vectors, both starting at the knee.
        u = np.array([hip_point[0] - knee_point[0],
                      hip_point[1] - knee_point[1]], dtype=np.float64)
        v = np.array([ankle_point[0] - knee_point[0],
                      ankle_point[1] - knee_point[1]], dtype=np.float64)

        norm_u = np.linalg.norm(u)
        norm_v = np.linalg.norm(v)

        if norm_u < 1e-6 or norm_v < 1e-6:
            return float("nan")

        cos_alpha = np.dot(u, v) / (norm_u * norm_v)
        cos_alpha_clamped = np.clip(cos_alpha, -1.0, 1.0)
        alpha_deg = float(np.degrees(np.arccos(cos_alpha_clamped)))
        return float(180.0 - alpha_deg)

    def compute_ankle_angle(
        self,
        knee_point: Tuple[float, float],
        ankle_point: Tuple[float, float],
        foot_point: Tuple[float, float],
    ) -> float:
        """
        Sagittal ankle angle from knee, ankle and foot index (toe) points.

        The interior angle between the shank (ankle -> knee) and the foot
        (ankle -> foot index) is about 90 degrees in a neutral stance:

            ankle = interior - 90  -> rewritten with compute_angle():
            ankle = (180 - interior) - 90 = compute_angle(knee, ankle, foot) - 90

        Sign: positive = dorsiflexion (toes towards the shin), negative =
        plantarflexion (toes pointing down). Because MediaPipe's foot index
        and ankle points are not exactly on the anatomical foot axis, the
        neutral reading is usually a few degrees off zero; compare changes,
        or subtract the value measured in a neutral standing pose.

        Returns:
            Ankle angle in degrees, or NaN for degenerate geometry.
        """
        flex = self.compute_angle(knee_point, ankle_point, foot_point)
        return flex - 90.0 if np.isfinite(flex) else float("nan")

    def apply_butterworth_filter(
        self,
        signal: np.ndarray,
        cutoff_hz: float = 6.0,
        fs: float = 30.0,
        order: int = 2,
    ) -> np.ndarray:
        """
        Applies a zero-phase 2nd-order low-pass Butterworth filter.

        OFFLINE ONLY: filtfilt runs the filter forwards and backwards over the
        whole recording, so it needs future samples. For live display use
        :class:`OnlineButterworthFilter`.

        Args:
            signal: 1D NumPy array of raw angle values.
            cutoff_hz: Cutoff frequency in Hz (default: 6.0 Hz).
            fs: Camera frame rate (default: 30.0 FPS).
            order: Filter order (default: 2).

        Returns:
            Filtered 1D NumPy angle array.
        """
        from scipy.signal import butter, filtfilt

        if len(signal) <= 3 * order:
            return signal

        nyquist = 0.5 * fs
        normal_cutoff = cutoff_hz / nyquist
        b, a = butter(order, normal_cutoff, btype="low", analog=False)
        return filtfilt(b, a, signal)

    def interpolate_to_encoder_timestamps(
        self,
        camera_timestamps: np.ndarray,
        camera_angles: np.ndarray,
        encoder_timestamps: np.ndarray,
    ) -> np.ndarray:
        """
        Linearly interpolates optical angles onto continuous hardware encoder timestamps.

        Args:
            camera_timestamps: 1D array of optical frame timestamps (seconds).
            camera_angles: 1D array of optical joint angles (degrees).
            encoder_timestamps: 1D array of hardware encoder timestamps (seconds).

        Returns:
            Time-aligned angle array matching encoder timestamps.
        """
        if len(camera_timestamps) == 0 or len(camera_angles) == 0:
            return np.full_like(encoder_timestamps, np.nan, dtype=np.float64)

        # Linear interpolation with NaN filling for extrapolation bounds
        aligned_angles = np.interp(
            encoder_timestamps,
            camera_timestamps,
            camera_angles,
            left=np.nan,
            right=np.nan,
        )
        return aligned_angles


class OnlineMedianFilter:
    """
    Causal running median over the last ``window`` valid samples.

    Removes single-frame spikes (MediaPipe occasionally puts a landmark in
    the wrong place for one frame) before the Butterworth filter, which
    would otherwise smear the spike over several frames. NaN samples are
    skipped; after ``reset_after_gap`` NaN samples in a row the history is
    cleared. Delay: (window - 1) / 2 frames.
    """

    def __init__(self, window: int = 5, reset_after_gap: int = 5) -> None:
        if window < 1:
            raise ValueError("window must be >= 1")
        from collections import deque

        self._buf: "deque[float]" = deque(maxlen=window)
        self._gap = 0
        self.reset_after_gap = reset_after_gap

    def reset(self) -> None:
        self._buf.clear()
        self._gap = 0

    def update(self, value: float) -> float:
        if value is None or not math.isfinite(value):
            self._gap += 1
            if self._gap >= self.reset_after_gap:
                self._buf.clear()
            return float("nan")
        self._gap = 0
        self._buf.append(value)
        return float(np.median(self._buf))


class OnlineButterworthFilter:
    """
    Causal (real-time) low-pass Butterworth filter, one sample at a time.

    Unlike :meth:`AngleCalculator.apply_butterworth_filter` (filtfilt,
    zero-phase, offline) this filter only uses past samples, so it can run on
    the live camera stream. It adds a small phase delay (roughly 20-30 ms for
    a 2nd-order 6 Hz filter at 30 FPS), which is acceptable for display. Use
    the offline filter for the final camera-vs-encoder comparison.

    NaN inputs (frames without a valid angle) return NaN and do not touch the
    filter state. After ``reset_after_gap`` consecutive NaN frames the state
    is re-initialised on the next valid sample, so an old value does not leak
    into a new movement.
    """

    def __init__(
        self,
        cutoff_hz: float = 6.0,
        fs: float = 30.0,
        order: int = 2,
        reset_after_gap: int = 5,
    ) -> None:
        from scipy.signal import butter, lfilter_zi

        if not 0.0 < cutoff_hz < 0.5 * fs:
            raise ValueError("cutoff_hz must be between 0 and fs/2")
        self._b, self._a = butter(order, cutoff_hz / (0.5 * fs), btype="low")
        self._zi_unit = lfilter_zi(self._b, self._a)
        self._zi: Optional[np.ndarray] = None
        self._gap = 0
        self.reset_after_gap = reset_after_gap

    def reset(self) -> None:
        """Clears the filter state; the next valid sample re-initialises it."""
        self._zi = None
        self._gap = 0

    def update(self, value: float) -> float:
        """
        Filters one new sample.

        Returns:
            The filtered value, or NaN if ``value`` is NaN.
        """
        from scipy.signal import lfilter

        if value is None or not math.isfinite(value):
            self._gap += 1
            if self._gap >= self.reset_after_gap:
                self._zi = None
            return float("nan")

        self._gap = 0
        if self._zi is None:
            # Start in steady state at the first value (no ramp-up from 0).
            self._zi = self._zi_unit * value
        out, self._zi = lfilter(self._b, self._a, [value], zi=self._zi)
        return float(out[0])
