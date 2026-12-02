"""Tests for the pure leg geometry of module2_interface_rmse.src.stick_figure."""

import math

import pytest

from module2_interface_rmse.src.stick_figure import leg_points


def test_straight_standing_leg_points_down_with_foot_forward():
    p = leg_points((0, 0), 10, 10, 3, knee_deg=0.0)
    assert p["knee"] == pytest.approx((0, 10))
    assert p["ankle"] == pytest.approx((0, 20))
    assert p["toe"] == pytest.approx((3, 20))


def test_knee_flexion_moves_ankle_backwards():
    p = leg_points((0, 0), 10, 10, 3, knee_deg=90.0)
    assert p["ankle"] == pytest.approx((-10, 10))  # figure faces +x, back is -x


def test_sitting_90_degrees_hangs_shank_down():
    p = leg_points((0, 0), 10, 10, 3, knee_deg=90.0, sitting=True)
    assert p["knee"] == pytest.approx((10, 0))
    assert p["ankle"] == pytest.approx((10, 10))


def test_dorsiflexion_lifts_toes():
    p = leg_points((0, 0), 10, 10, 3, knee_deg=0.0, ankle_deg=20.0)
    assert p["toe"][1] < 20  # screen y grows downwards
    assert p["toe"][0] == pytest.approx(3 * math.cos(math.radians(20)))


def test_nan_angles_draw_neutral_leg():
    p = leg_points((0, 0), 10, 10, 3, knee_deg=float("nan"), ankle_deg=float("nan"))
    assert p["ankle"] == pytest.approx((0, 20))
