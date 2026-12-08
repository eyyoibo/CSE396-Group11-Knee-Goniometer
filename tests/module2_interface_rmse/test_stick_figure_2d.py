"""Tests for the pure leg geometry of module2_interface_rmse.src.stick_figure_2d."""

import math

import pytest

from module2_interface_rmse.src.stick_figure_2d import (
    MAX_DRAG_KNEE_DEG,
    distance_to_segment,
    knee_angle_from_point,
    leg_points,
)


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


class TestKneeAngleFromPoint:
    @pytest.mark.parametrize("sitting", [False, True])
    @pytest.mark.parametrize("angle", [0.0, 30.0, 90.0, 120.0])
    def test_inverts_leg_points(self, angle, sitting):
        ankle = leg_points((0, 0), 10, 10, 3, knee_deg=angle, sitting=sitting)["ankle"]
        assert knee_angle_from_point((0, 0), 10, ankle, sitting) == pytest.approx(angle)

    def test_foot_in_front_of_body_is_a_straight_leg(self):
        assert knee_angle_from_point((0, 0), 10, (30, 12)) == 0.0

    def test_extreme_flexion_is_limited(self):
        assert knee_angle_from_point((0, 0), 10, (0, -50)) == MAX_DRAG_KNEE_DEG


class TestDistanceToSegment:
    def test_perpendicular_distance(self):
        assert distance_to_segment((5, 3), (0, 0), (10, 0)) == pytest.approx(3.0)

    def test_beyond_the_end_uses_the_end_point(self):
        assert distance_to_segment((13, 4), (0, 0), (10, 0)) == pytest.approx(5.0)

    def test_zero_length_segment(self):
        assert distance_to_segment((3, 4), (0, 0), (0, 0)) == pytest.approx(5.0)
