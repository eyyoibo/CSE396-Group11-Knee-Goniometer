"""Tests for scripts/analyze_static_holds.py hold detection."""

import importlib.util
from pathlib import Path

import numpy as np
import pytest

_spec = importlib.util.spec_from_file_location(
    "analyze_static_holds",
    Path(__file__).resolve().parent.parent / "scripts" / "analyze_static_holds.py",
)
ash = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ash)


def _synthetic(levels, fs=30, hold_s=5.0, move_s=1.5, noise=0.5, seed=0):
    rng = np.random.default_rng(seed)
    seq, cur = [], levels[0] + 20
    for lv in levels:
        seq += list(np.linspace(cur, lv, int(move_s * fs)))
        seq += [lv] * int(hold_s * fs)
        cur = lv
    a = np.array(seq) + rng.normal(0, noise, len(seq))
    return np.arange(len(a)) / fs, a


def test_finds_each_hold_and_its_mean():
    levels = [0, 30, 60, 90]
    t, a = _synthetic(levels)
    holds = ash.find_holds(t, a)
    assert len(holds) == 4
    for h, lv in zip(holds, levels):
        assert h.mean_deg == pytest.approx(lv, abs=0.5)


def test_summary_metrics():
    holds = [ash.Hold(0, 1, m, 0, 10) for m in (2.0, 28.0, 61.0)]
    s = ash.summarize(holds, [0.0, 30.0, 60.0])
    assert s["mae"] == pytest.approx(5.0 / 3)
    assert s["bias"] == pytest.approx(1.0 / 3)
    assert s["max_abs"] == pytest.approx(2.0)


def test_continuous_motion_has_no_holds():
    t = np.arange(300) / 30
    a = 45 + 40 * np.sin(2 * np.pi * 0.5 * t)
    assert ash.find_holds(t, a) == []
