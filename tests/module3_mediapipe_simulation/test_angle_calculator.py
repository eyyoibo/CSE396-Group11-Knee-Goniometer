"""
Unit Tests for AngleCalculator

Tests 2D vector dot-product angle calculations, Butterworth low-pass filtering,
and temporal sample interpolation.
"""

import math
import pytest
import numpy as np
from scipy.signal import butter, filtfilt  # reference implementation only

from module3_mediapipe_simulation.src.angle_calculator import (
    AngleCalculator,
    butterworth_lowpass_coefficients,
)


@pytest.mark.parametrize("cutoff_hz, fs", [(6.0, 30.0), (3.0, 30.0), (1.0, 100.0), (14.0, 30.0)])
def test_own_coefficients_match_scipy(cutoff_hz: float, fs: float) -> None:
    """The closed-form 2nd-order coefficients equal scipy.signal.butter."""
    b, a = butterworth_lowpass_coefficients(cutoff_hz, fs)
    b_ref, a_ref = butter(2, cutoff_hz / (0.5 * fs))
    np.testing.assert_allclose(b, b_ref, rtol=0, atol=1e-12)
    np.testing.assert_allclose(a, a_ref, rtol=0, atol=1e-12)


@pytest.mark.parametrize("cutoff_hz", [0.0, 15.0, -1.0])
def test_own_coefficients_reject_invalid_cutoff(cutoff_hz: float) -> None:
    """The cutoff must lie strictly between 0 and the Nyquist frequency."""
    with pytest.raises(ValueError):
        butterworth_lowpass_coefficients(cutoff_hz, 30.0)


@pytest.mark.parametrize("length", [10, 50, 500])
def test_own_zero_phase_filter_matches_scipy_filtfilt(length: int) -> None:
    """Forward-backward filtering gives the same result as scipy.signal.filtfilt."""
    t = np.arange(length) / 30.0
    signal = 40 + 30 * np.sin(2 * np.pi * 0.5 * t)
    signal += np.random.default_rng(length).normal(0.0, 2.0, length)
    filtered = AngleCalculator().apply_butterworth_filter(signal, cutoff_hz=6.0, fs=30.0)
    np.testing.assert_allclose(filtered, filtfilt(*butter(2, 0.4), signal), rtol=0, atol=1e-9)


class TestAngleCalculator:
    """Test suite for AngleCalculator class."""

    def setup_method(self) -> None:
        """Initialize calculator instance before each test."""
        self.calculator = AngleCalculator()

    def test_straight_leg_is_zero_flexion(self) -> None:
        """Verify that collinear leg segments yield zero degrees flexion."""
        angle = self.calculator.compute_angle((0, 0), (0, 1), (0, 2))
        assert angle == pytest.approx(0.0, abs=0.1)

    def test_right_angle_90_degrees(self) -> None:
        """Verify that perpendicular leg segments yield 90 degrees flexion."""
        angle = self.calculator.compute_angle((0, 2), (0, 0), (2, 0))
        assert angle == pytest.approx(90.0, abs=0.1)

    def test_known_angle_45_degrees(self) -> None:
        """Verify flexion for an analytically known 135-degree interior angle."""
        # The vectors (-1, 0) and (1, 1) form a 135-degree interior angle.
        angle = self.calculator.compute_angle((-1, 0), (0, 0), (1, 1))
        assert angle == pytest.approx(45.0, abs=0.1)

    def test_degenerate_input_returns_nan(self) -> None:
        """A zero-length hip-to-knee vector must return NaN, not 0 (full extension)."""
        angle = self.calculator.compute_angle((0, 0), (0, 0), (1, 0))
        assert math.isnan(angle)

    def test_butterworth_filter_smooths_noise(self) -> None:
        """Verify the filter reduces frame-to-frame variation in a noisy signal."""
        sample_rate = 30.0
        timestamps = np.arange(300) / sample_rate
        signal = np.sin(2 * np.pi * 1.0 * timestamps)
        noise = np.random.default_rng(42).normal(0.0, 0.5, size=timestamps.size)
        noisy_signal = signal + noise

        filtered_signal = self.calculator.apply_butterworth_filter(noisy_signal)

        assert len(filtered_signal) == len(noisy_signal)
        assert np.var(np.diff(filtered_signal)) < np.var(np.diff(noisy_signal))

    def test_butterworth_filter_returns_short_input_unchanged(self) -> None:
        """Verify signals shorter than three times the filter order bypass filtering."""
        signal = np.arange(5, dtype=np.float64)
        filtered_signal = self.calculator.apply_butterworth_filter(signal, order=2)
        np.testing.assert_array_equal(filtered_signal, signal)

    def test_butterworth_filter_keeps_nan_and_filters_each_run(self) -> None:
        """NaN frames stay NaN and each valid run is filtered on its own."""
        rng = np.random.default_rng(1)
        first, second = rng.normal(size=40), rng.normal(size=25)
        signal = np.concatenate((first, [np.nan, np.nan], second, [np.nan], [1.0, 2.0]))

        filtered = self.calculator.apply_butterworth_filter(signal)

        np.testing.assert_array_equal(np.isnan(filtered), np.isnan(signal))
        np.testing.assert_allclose(filtered[:40], filtfilt(*butter(2, 0.4), first), atol=1e-9)
        np.testing.assert_allclose(filtered[42:67], filtfilt(*butter(2, 0.4), second), atol=1e-9)
        np.testing.assert_array_equal(filtered[-2:], [1.0, 2.0])  # too short: unchanged

    @pytest.mark.parametrize("length", [7, 8, 9])
    def test_butterworth_filter_handles_lengths_7_to_9(self, length: int) -> None:
        """Signals a little longer than 3 * order used to crash SciPy's filtfilt."""
        signal = np.random.default_rng(length).normal(size=length)
        filtered = self.calculator.apply_butterworth_filter(signal)
        expected = filtfilt(*butter(2, 0.4), signal, padlen=length - 1)
        np.testing.assert_allclose(filtered, expected, atol=1e-9)

    def test_butterworth_filter_rejects_unsupported_order(self) -> None:
        """Only the 2nd-order filter is implemented."""
        with pytest.raises(ValueError):
            self.calculator.apply_butterworth_filter(np.zeros(20), order=4)

    def test_interpolation_matches_timestamps(self) -> None:
        """Verify interpolation, out-of-range handling, and empty camera input."""
        camera_timestamps = np.array([0.0, 1.0, 2.0])
        camera_angles = np.array([0.0, 10.0, 20.0])
        interpolated = self.calculator.interpolate_to_encoder_timestamps(
            camera_timestamps,
            camera_angles,
            np.array([0.5, 1.5]),
        )
        assert interpolated == pytest.approx([5.0, 15.0], abs=0.1)

        outside_range = self.calculator.interpolate_to_encoder_timestamps(
            camera_timestamps,
            camera_angles,
            np.array([-0.5, 2.5]),
        )
        assert np.isnan(outside_range).all()

        empty_camera = self.calculator.interpolate_to_encoder_timestamps(
            np.array([]),
            np.array([]),
            np.array([0.5, 1.5]),
        )
        assert np.isnan(empty_camera).all()

    def test_interpolation_matches_numpy_on_clean_data(self) -> None:
        """Own interpolation equals np.interp, also for unsorted encoder times."""
        rng = np.random.default_rng(3)
        camera_t = np.cumsum(rng.uniform(0.02, 0.05, 300))  # jittery ~30 FPS
        camera_angles = rng.uniform(0.0, 120.0, 300)
        encoder_t = rng.uniform(camera_t[0] - 1.0, camera_t[-1] + 1.0, 2000)  # unsorted
        encoder_t[:3] = camera_t[[0, 10, -1]]  # exact frame times

        got = self.calculator.interpolate_to_encoder_timestamps(
            camera_t, camera_angles, encoder_t)
        expected = np.interp(encoder_t, camera_t, camera_angles, left=np.nan, right=np.nan)
        np.testing.assert_allclose(got, expected, rtol=0, atol=1e-9, equal_nan=True)

    def test_interpolation_nan_neighbour_gives_nan(self) -> None:
        """A query next to a frame without a valid pose stays NaN."""
        got = self.calculator.interpolate_to_encoder_timestamps(
            np.array([0.0, 1.0, 2.0, 3.0]),
            np.array([0.0, np.nan, 20.0, 30.0]),
            np.array([0.5, 1.5, 1.0, 2.0, 2.5]),
        )
        np.testing.assert_allclose(got, [np.nan, np.nan, np.nan, 20.0, 25.0], equal_nan=True)

    def test_interpolation_single_camera_sample(self) -> None:
        """With one camera frame only its exact time has a value."""
        got = self.calculator.interpolate_to_encoder_timestamps(
            np.array([1.0]), np.array([5.0]), np.array([0.5, 1.0, 1.5]))
        np.testing.assert_allclose(got, [np.nan, 5.0, np.nan], equal_nan=True)

    @pytest.mark.parametrize("camera_t, camera_angles", [
        ([0.0, 2.0, 1.0], [0.0, 1.0, 2.0]),  # not increasing
        ([0.0, 1.0, 1.0], [0.0, 1.0, 2.0]),  # repeated time
        ([0.0, 1.0], [0.0, 1.0, 2.0]),  # length mismatch
    ])
    def test_interpolation_rejects_bad_camera_input(self, camera_t, camera_angles) -> None:
        """Invalid camera input raises instead of silently returning wrong angles."""
        with pytest.raises(ValueError):
            self.calculator.interpolate_to_encoder_timestamps(
                np.array(camera_t), np.array(camera_angles), np.array([0.5]))
