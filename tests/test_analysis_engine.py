"""
Unit Tests for AnalysisEngine

Tests sliding window RMSE/MAE discrepancy calculation and Bland-Altman statistical analysis.
"""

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
