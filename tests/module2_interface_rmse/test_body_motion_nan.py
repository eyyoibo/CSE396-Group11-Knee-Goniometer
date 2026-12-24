"""
A NaN landmark must not stay in the 3D figure: the filter used to keep it as its state
and returned NaN for every later frame.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math

import pytest

from module2_interface_rmse.src.body_motion import (
    L_KNEE,
    BodyMotion,
    OneEuroFilter,
    image_landmarks_from_world,
    synthetic_world_landmarks,
)


@pytest.mark.parametrize("bad", [math.nan, math.inf, -math.inf])
def test_filter_recovers_after_a_non_finite_sample(bad):
    f = OneEuroFilter()
    f.update(1.0, 1 / 30)
    assert not math.isfinite(f.update(bad, 1 / 30))
    assert f.update(1.0, 1 / 30) == 1.0


@pytest.mark.parametrize("first_bad_frame", [0, 5])
def test_joint_without_a_position_is_held_like_a_hidden_one(first_bad_frame):
    world = synthetic_world_landmarks()
    image = image_landmarks_from_world(world)
    broken = list(world)
    broken[L_KNEE] = (math.nan, world[L_KNEE][1], world[L_KNEE][2], 0.95)
    motion = BodyMotion(knees_from_encoders=False)
    for k in range(20):
        bad = first_bad_frame <= k < first_bad_frame + 5
        frame = motion.update(k / 30, image, broken if bad else world, 16 / 9)
        assert all(math.isfinite(c) for p in frame.points for c in p)
        assert frame.seen[L_KNEE] is not bad
    assert frame.state == "tracking"
