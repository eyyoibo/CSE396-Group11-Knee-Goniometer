"""
Unit Tests for AngleCalculator

Tests 2D vector dot-product angle calculations, Butterworth low-pass filtering,
and temporal sample interpolation.
"""

import pytest
import numpy as np

from module3_mediapipe_simulation.src.angle_calculator import AngleCalculator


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

    def test_degenerate_input_returns_zero(self) -> None:
        """Verify a zero-length hip-to-knee vector returns zero flexion."""
        angle = self.calculator.compute_angle((0, 0), (0, 0), (1, 0))
        assert angle == pytest.approx(0.0, abs=0.1)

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

    def test_interpolation_matches_timestamps(self) -> None:
        """Verify interpolation, out-of-range handling, and empty camera input."""
        camera_timestamps = np.array([0.0, 1.0, 2.0])
        camera_angles = np.array([0.0, 10.0, 20.0])
        interpolated = self.calculator.interpolate_to_encoder_timestamps(
            camera_timestamps,
            camera_angles,
            np.array([0.5, 1.5]),
        )
        np.testing.assert_allclose(interpolated, [5.0, 15.0], atol=0.1)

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
