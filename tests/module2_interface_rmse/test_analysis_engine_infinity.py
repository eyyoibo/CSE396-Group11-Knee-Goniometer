"""
An infinite angle counts as missing in every agreement figure. The sliding errors and the
Bland-Altman values used to include it, although ``n`` and the bias next to them did not.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math

import numpy as np
import pytest

from module2_interface_rmse.src.analysis_engine import AnalysisEngine
from module2_interface_rmse.src.comparison import LiveComparison


@pytest.mark.parametrize("bad", [math.inf, -math.inf])
def test_infinite_samples_are_excluded(bad):
    engine = AnalysisEngine()
    encoder = np.array([10.0, 20.0, 30.0, bad])
    camera = np.array([12.0, bad, 34.0, 1.0])
    assert engine.compute_sliding_mae(encoder, camera) == pytest.approx(3.0)
    assert engine.compute_sliding_rmse(encoder, camera) == pytest.approx(math.sqrt(10.0))
    result = engine.compute_bland_altman(encoder, camera)
    assert result["bias"] == pytest.approx(3.0)
    assert result["sd"] == pytest.approx(math.sqrt(2.0))


def test_the_live_window_is_consistent():
    comparison = LiveComparison()
    comparison.add(0.0, "left", 10.0, 12.0)
    comparison.add(0.1, "left", 10.0, math.inf)
    window = comparison.window_stats()
    assert window["n"] == 1
    assert window["mae"] == window["rmse"] == window["bias"] == pytest.approx(2.0)
