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

        OFFLINE ONLY: the filter runs forwards and then backwards over the
        whole recording (forward-backward filtering), so it needs future
        samples. The two passes cancel each other's phase delay. For live
        display use :class:`OnlineButterworthFilter`.

        NaN samples (frames without a valid angle) stay NaN. Each run of
        consecutive valid samples is filtered on its own, so one lost frame
        does not spoil the whole recording. Runs of ``3 * order`` samples or
        fewer are too short to filter and are returned unchanged.

        Args:
            signal: 1D NumPy array of raw angle values.
            cutoff_hz: Cutoff frequency in Hz (default: 6.0 Hz).
            fs: Camera frame rate (default: 30.0 FPS).
            order: Filter order; only 2 is implemented.

        Returns:
            Filtered 1D NumPy angle array (a new array).

        Raises:
            ValueError: If ``order`` is not 2 or ``cutoff_hz`` is not in (0, fs/2).
        """
        filt = OnlineButterworthFilter(cutoff_hz, fs, order)  # validates the arguments
        x = np.asarray(signal, dtype=np.float64)
        out = x.copy()
        # Start/stop indices of the runs of finite samples.
        edges = np.flatnonzero(np.diff(np.concatenate(([0], np.isfinite(x), [0])).astype(int)))
        for start, stop in zip(edges[::2], edges[1::2]):
            if stop - start > 3 * order:
                out[start:stop] = _zero_phase(filt, x[start:stop])
        return out

    def interpolate_to_encoder_timestamps(
        self,
        camera_timestamps: np.ndarray,
        camera_angles: np.ndarray,
        encoder_timestamps: np.ndarray,
    ) -> np.ndarray:
        """
        Linearly interpolates optical angles onto continuous hardware encoder timestamps.

        For an encoder time t between two camera frames t_i <= t <= t_i+1::

            theta(t) = theta_i + (theta_i+1 - theta_i) * (t - t_i) / (t_i+1 - t_i)

        Rules:
            * t outside the camera recording -> NaN (no extrapolation).
            * t exactly on a camera frame -> that frame's angle.
            * a neighbouring frame is NaN (no valid pose) -> NaN; this follows
              from the formula, since any arithmetic with NaN gives NaN.

        The encoder times are visited in sorted order while a second index
        walks forward through the camera frames, so each list is scanned once.

        Args:
            camera_timestamps: 1D array of optical frame timestamps (seconds),
                strictly increasing.
            camera_angles: 1D array of optical joint angles (degrees).
            encoder_timestamps: 1D array of hardware encoder timestamps
                (seconds), in any order.

        Returns:
            Time-aligned angle array matching encoder timestamps.

        Raises:
            ValueError: If the camera arrays differ in length or the camera
                timestamps are not strictly increasing.
        """
        t = np.asarray(camera_timestamps, dtype=np.float64)
        theta = np.asarray(camera_angles, dtype=np.float64)
        query = np.asarray(encoder_timestamps, dtype=np.float64)
        out = np.full(query.shape, np.nan)
        if len(t) == 0 or len(theta) == 0:
            return out
        if len(t) != len(theta):
            raise ValueError("camera_timestamps and camera_angles differ in length")
        if not np.all(np.diff(t) > 0):
            raise ValueError("camera_timestamps must be strictly increasing")

        i = 0  # index of the last camera frame at or before the current query
        for k in np.argsort(query):
            q = query[k]
            if not t[0] <= q <= t[-1]:  # also skips NaN query times
                continue
            while i + 1 < len(t) and t[i + 1] <= q:
                i += 1
            if t[i] == q:
                out[k] = theta[i]
            else:  # t[i] < q < t[i + 1]
                out[k] = theta[i] + (theta[i + 1] - theta[i]) * (q - t[i]) / (t[i + 1] - t[i])
        return out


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


# Redesign of the causal filter from the measured frame rate (issue #78), as
# in the mobile app (motionPipeline.ts setSmoothing, filters.ts DisplaySmoother).
MIN_SAMPLE_RATE_HZ = 8.0
MAX_SAMPLE_RATE_HZ = 60.0
RATE_TOLERANCE = 0.25  # redesign when the rate differs from the design by more
MAX_CUTOFF_RATIO = 0.45  # cutoff at most 0.45 x rate, safely below Nyquist (0.5)


class OnlineButterworthFilter:
    """
    Causal (real-time) low-pass Butterworth filter, one sample at a time.

    Unlike :meth:`AngleCalculator.apply_butterworth_filter` (forward-backward,
    zero-phase, offline) this filter only uses past samples, so it can run on
    the live camera stream. It adds a small phase delay (roughly 20-30 ms for
    a 2nd-order 6 Hz filter at 30 FPS), which is acceptable for display. Use
    the offline filter for the final camera-vs-encoder comparison.

    NaN inputs (frames without a valid angle) return NaN and do not touch the
    filter state. After ``reset_after_gap`` consecutive NaN frames the state
    is re-initialised on the next valid sample, so an old value does not leak
    into a new movement.

    The filter is computed by hand (no SciPy). Each sample goes through the
    difference equation in transposed direct form II, which keeps two state
    values z1, z2::

        y   = b0*x + z1
        z1' = b1*x - a1*y + z2
        z2' = b2*x - a2*y

    The coefficients depend on the sample rate. A camera often delivers fewer
    frames than its driver reports (21 instead of 30 FPS in the baseline); a
    filter designed for 30 FPS that runs at 21 has a real cutoff 30 % lower
    than intended, and more lag. :meth:`set_sample_rate` redesigns it from the
    measured rate.
    """

    def __init__(
        self,
        cutoff_hz: float = 6.0,
        fs: float = 30.0,
        order: int = 2,
        reset_after_gap: int = 5,
    ) -> None:
        if order != 2:
            raise ValueError("only order=2 is implemented")
        self.cutoff_hz = cutoff_hz  # requested cutoff
        self._design(cutoff_hz, fs)  # raises ValueError outside (0, fs/2)
        self._state: Optional[Tuple[float, float]] = None  # (z1, z2)
        self._last = float("nan")  # last output, to continue after a redesign
        self._gap = 0
        self.reset_after_gap = reset_after_gap

    def _design(self, cutoff_hz: float, fs: float) -> None:
        b, a = butterworth_lowpass_coefficients(cutoff_hz, fs)
        self._b0, self._b1, self._b2 = map(float, b)
        _, self._a1, self._a2 = map(float, a)
        self.fs = fs
        self.effective_cutoff_hz = cutoff_hz

    def _steady_state(self, value: float) -> Tuple[float, float]:
        """State (z1, z2) as if the input had always been ``value``."""
        z2 = (self._b2 - self._a2) * value
        return (self._b1 - self._a1) * value + z2, z2

    def set_sample_rate(self, fs: float) -> bool:
        """
        Redesigns the filter for a measured sample rate ``fs`` (Hz).

        Nothing happens while ``fs`` stays within RATE_TOLERANCE (25 %) of the
        rate the filter is designed for, so FPS noise does not redesign it
        every frame. Otherwise ``fs`` is clamped to 8 - 60 Hz, the cutoff to at
        most 0.45 x fs, and the filter continues from its last output without
        a jump (steady state at that value).

        Returns:
            True if the filter was redesigned.
        """
        if fs is None or not math.isfinite(fs) or fs <= 0:
            return False
        fs = min(max(fs, MIN_SAMPLE_RATE_HZ), MAX_SAMPLE_RATE_HZ)
        if abs(fs - self.fs) <= RATE_TOLERANCE * self.fs:
            return False
        self._design(min(self.cutoff_hz, MAX_CUTOFF_RATIO * fs), fs)
        if self._state is not None and math.isfinite(self._last):
            self._state = self._steady_state(self._last)
        return True

    def reset(self) -> None:
        """Clears the filter state; the next valid sample re-initialises it."""
        self._state = None
        self._last = float("nan")
        self._gap = 0

    def update(self, value: float) -> float:
        """
        Filters one new sample.

        Returns:
            The filtered value, or NaN if ``value`` is NaN.
        """
        if value is None or not math.isfinite(value):
            self._gap += 1
            if self._gap >= self.reset_after_gap:
                self._state = None
            return float("nan")

        self._gap = 0
        if self._state is None:
            # Start in steady state at the first value (no ramp-up from 0):
            # as if the input had always been `value`. The DC gain is 1, so
            # the output is `value` too; solve the equations above for z1, z2.
            self._state = self._steady_state(value)
        z1, z2 = self._state
        y = self._b0 * value + z1
        self._state = (self._b1 * value - self._a1 * y + z2, self._b2 * value - self._a2 * y)
        self._last = float(y)
        return float(y)


def butterworth_lowpass_coefficients(cutoff_hz: float, fs: float) -> Tuple[np.ndarray, np.ndarray]:
    """
    2nd-order low-pass Butterworth coefficients via the bilinear transform.

    With ``K = tan(pi * cutoff_hz / fs)`` (frequency pre-warping) and
    ``n = 1 / (1 + sqrt(2)*K + K^2)``::

        b = [K^2*n, 2*K^2*n, K^2*n]
        a = [1, 2*(K^2 - 1)*n, (1 - sqrt(2)*K + K^2)*n]

    These equal ``scipy.signal.butter(2, cutoff_hz / (fs / 2))``.

    Returns:
        ``(b, a)``: numerator and denominator coefficients, ``a[0] == 1``.

    Raises:
        ValueError: If ``cutoff_hz`` is not in (0, fs/2).
    """
    if not 0.0 < cutoff_hz < 0.5 * fs:
        raise ValueError("cutoff_hz must be between 0 and fs/2")
    k = math.tan(math.pi * cutoff_hz / fs)
    n = 1.0 / (1.0 + math.sqrt(2.0) * k + k * k)
    b0 = k * k * n
    b = np.array([b0, 2.0 * b0, b0])
    a = np.array([1.0, 2.0 * (k * k - 1.0) * n, (1.0 - math.sqrt(2.0) * k + k * k) * n])
    return b, a


def _zero_phase(filt: OnlineButterworthFilter, x: np.ndarray) -> np.ndarray:
    """
    Forward-backward filtering of a finite 1D signal (same result as SciPy's
    ``filtfilt`` with its default odd padding).

    Both ends are padded with a point-mirrored copy of the signal so that the
    start-up transient falls on the padding, which is cut off at the end.
    """
    pad = min(9, len(x) - 1)  # 9 = SciPy default, 3 * number of coefficients
    head = 2.0 * x[0] - x[pad:0:-1]
    tail = 2.0 * x[-1] - x[-2:-pad - 2:-1]
    y = np.concatenate((head, x, tail))
    for _ in range(2):  # forward pass, then the same pass on the reversed output
        filt.reset()
        y = np.array([filt.update(v) for v in y])[::-1]
    return y[pad:pad + len(x)]
