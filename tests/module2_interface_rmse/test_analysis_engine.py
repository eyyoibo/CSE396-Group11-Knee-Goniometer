"""
Unit Tests for AnalysisEngine

Tests sliding window RMSE/MAE discrepancy calculation and Bland-Altman statistical analysis.
"""

import math

import pytest
import numpy as np

from module2_interface_rmse.src.analysis_engine import AnalysisEngine


class TestAnalysisEngine:
    """Test suite for AnalysisEngine class."""

    def setup_method(self) -> None:
        """Initialize analysis engine instance before each test."""
        self.engine = AnalysisEngine()

    def test_rmse_identical_signals_is_zero(self) -> None:
        """
        Verify that RMSE between identical sensor and camera streams is 0.0.
        """
        signals = np.array([10.0, 20.0, 30.0])

        assert self.engine.compute_sliding_rmse(signals, signals) == 0.0
        assert self.engine.compute_sliding_mae(signals, signals) == 0.0

    def test_rmse_known_values(self) -> None:
        """
        Verify RMSE against its analytical value for known paired samples.
        """
        encoder = np.array([0.0, 0.0, 0.0])
        camera = np.array([3.0, 4.0, 0.0])

        assert self.engine.compute_sliding_rmse(encoder, camera) == pytest.approx(
            np.sqrt(25.0 / 3.0)
        )

    def test_mae_known_values(self) -> None:
        """
        Verify Mean Absolute Error against known analytical values.
        """
        encoder = np.array([0.0, 0.0, 0.0])
        camera = np.array([3.0, 4.0, 0.0])

        assert self.engine.compute_sliding_mae(encoder, camera) == pytest.approx(7.0 / 3.0)

    def test_nan_pairs_are_excluded(self) -> None:
        """Verify NaN samples are excluded from sliding RMSE and MAE."""
        encoder = np.array([0.0, 0.0, 0.0])
        camera = np.array([3.0, np.nan, 0.0])

        rmse = self.engine.compute_sliding_rmse(encoder, camera)
        mae = self.engine.compute_sliding_mae(encoder, camera)

        assert rmse == pytest.approx(np.sqrt(9.0 / 2.0))
        assert mae == pytest.approx(3.0 / 2.0)
        assert not np.isnan(rmse)
        assert not np.isnan(mae)

    def test_all_nan_window_returns_zero(self) -> None:
        """Verify sliding metrics return zero when no valid pairs remain."""
        encoder = np.array([0.0, 1.0, 2.0])
        camera = np.full(3, np.nan)

        assert self.engine.compute_sliding_rmse(encoder, camera) == 0.0
        assert self.engine.compute_sliding_mae(encoder, camera) == 0.0

    def test_empty_input_returns_zero(self) -> None:
        """Verify sliding metrics preserve their empty-input behavior."""
        empty = np.array([])

        assert self.engine.compute_sliding_rmse(empty, empty) == 0.0
        assert self.engine.compute_sliding_mae(empty, empty) == 0.0

    def test_sliding_window_updates(self) -> None:
        """
        Verify only samples in a one-second trailing window affect the metrics.
        """
        engine = AnalysisEngine(window_seconds=1.0, sample_rate_hz=10.0)
        encoder = np.zeros(100)
        camera = np.zeros(100)
        camera[-10:] = 2.0

        assert engine.compute_sliding_rmse(encoder, camera) == pytest.approx(2.0)
        assert engine.compute_sliding_mae(encoder, camera) == pytest.approx(2.0)

    def test_bland_altman_no_bias(self) -> None:
        """
        Verify that zero-mean symmetric noise produces near-zero mean bias in Bland-Altman analysis.
        """
        encoder = np.zeros(3)
        camera = np.array([-1.0, 0.0, 1.0])

        results = self.engine.compute_bland_altman(encoder, camera)

        assert results["bias"] == pytest.approx(0.0)
        assert results["sd"] == pytest.approx(1.0)

    def test_bland_altman_with_known_bias(self) -> None:
        """
        Verify bias, sample standard deviation, and limits of agreement analytically.
        """
        encoder = np.zeros(3)
        camera = np.array([2.0, 3.0, 4.0])

        results = self.engine.compute_bland_altman(encoder, camera)
        bias = 3.0
        sd = 1.0

        assert results["bias"] == pytest.approx(bias)
        assert results["sd"] == pytest.approx(sd)
        assert results["upper_loa"] == pytest.approx(bias + 1.96 * sd)
        assert results["lower_loa"] == pytest.approx(bias - 1.96 * sd)

    def test_bland_altman_excludes_nan_pairs(self) -> None:
        """Verify Bland-Altman analysis excludes pairs containing NaN."""
        encoder = np.array([0.0, 0.0, 0.0, 0.0])
        camera = np.array([2.0, np.nan, 3.0, 4.0])

        results = self.engine.compute_bland_altman(encoder, camera)

        assert results["bias"] == pytest.approx(3.0)
        assert results["sd"] == pytest.approx(1.0)

    def test_bland_altman_all_nan_returns_zeros(self) -> None:
        """Verify Bland-Altman analysis returns its documented empty result."""
        encoder = np.zeros(3)
        camera = np.full(3, np.nan)

        assert self.engine.compute_bland_altman(encoder, camera) == {
            "bias": 0.0,
            "sd": 0.0,
            "upper_loa": 0.0,
            "lower_loa": 0.0,
        }


class TestPeakDiscrepancy:
    """Peak angle discrepancy at maximum flexion (issue_08)."""

    def setup_method(self) -> None:
        self.engine = AnalysisEngine()

    def test_reports_the_error_at_the_largest_encoder_angle(self) -> None:
        # Maximum flexion is 90 deg, where the camera reads 4 deg less.
        encoder = np.array([10.0, 50.0, 90.0, 40.0])
        camera = np.array([11.0, 51.5, 86.0, 41.0])

        result = self.engine.compute_peak_discrepancy(encoder, camera)

        assert result["peak_flexion"] == pytest.approx(90.0)
        assert result["discrepancy"] == pytest.approx(-4.0)
        assert result["abs_discrepancy"] == pytest.approx(4.0)

    def test_peak_is_taken_from_the_encoder_not_the_camera(self) -> None:
        # The camera's own maximum is elsewhere; the encoder is the reference.
        encoder = np.array([30.0, 100.0])
        camera = np.array([120.0, 95.0])

        result = self.engine.compute_peak_discrepancy(encoder, camera)

        assert result["peak_flexion"] == pytest.approx(100.0)
        assert result["discrepancy"] == pytest.approx(-5.0)

    def test_pairs_with_nan_are_ignored(self) -> None:
        # The true maximum was occluded, so the next valid pair is reported.
        encoder = np.array([20.0, 120.0, 80.0])
        camera = np.array([22.0, np.nan, 83.0])

        result = self.engine.compute_peak_discrepancy(encoder, camera)

        assert result["peak_flexion"] == pytest.approx(80.0)
        assert result["discrepancy"] == pytest.approx(3.0)

    def test_no_valid_pair_returns_nan(self) -> None:
        result = self.engine.compute_peak_discrepancy(np.zeros(3), np.full(3, np.nan))

        assert math.isnan(result["peak_flexion"])
        assert math.isnan(result["discrepancy"])
        assert math.isnan(result["abs_discrepancy"])

    def test_empty_and_mismatched_input_returns_nan(self) -> None:
        for encoder, camera in ((np.array([]), np.array([])),
                                (np.zeros(3), np.zeros(2))):
            result = self.engine.compute_peak_discrepancy(encoder, camera)
            assert math.isnan(result["peak_flexion"])


class TestBlandAltmanExport:
    """PNG export of the Bland-Altman figure (issue_09)."""

    def setup_method(self) -> None:
        self.engine = AnalysisEngine()

    def test_writes_a_png_file(self, tmp_path) -> None:
        rng = np.random.default_rng(3)
        encoder = np.linspace(0.0, 120.0, 400)
        camera = encoder + 2.0 + rng.normal(0.0, 1.5, encoder.size)
        target = tmp_path / "figures" / "ba.png"

        written = self.engine.export_bland_altman_plot(encoder, camera, target)

        assert written == target
        assert target.is_file()
        # A PNG always starts with this 8-byte signature.
        assert target.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n"

    def test_nan_only_input_writes_nothing(self, tmp_path) -> None:
        target = tmp_path / "ba.png"

        written = self.engine.export_bland_altman_plot(
            np.zeros(5), np.full(5, np.nan), target)

        assert written is None
        assert not target.exists()

    def test_mismatched_lengths_write_nothing(self, tmp_path) -> None:
        target = tmp_path / "ba.png"

        assert self.engine.export_bland_altman_plot(
            np.zeros(4), np.zeros(3), target) is None
        assert not target.exists()
