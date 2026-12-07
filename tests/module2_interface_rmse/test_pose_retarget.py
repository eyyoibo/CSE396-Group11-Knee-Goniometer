"""Tests for camera landmarks -> 3D figure pose (module2_interface_rmse.src.pose_retarget)."""

import dataclasses
import math
import random

import pytest

from module2_interface_rmse.src.figure3d import (
    SHANK,
    THIGH,
    encoder_pose,
    knee_flexion_deg,
    pose_joints,
    pose_parts,
    vdot,
)
from module2_interface_rmse.src.pose_retarget import (
    L_ANKLE,
    L_HIP,
    L_KNEE,
    LANDMARK_COUNT,
    LEG_EASE_S,
    LEG_HOLD_S,
    LEG_MIN_VISIBILITY,
    R_ANKLE,
    R_HIP,
    R_KNEE,
    PoseTracker,
    blend_poses,
    leg_is_seen,
    leg_out_of_frame,
    pose_from_landmarks,
    synthetic_landmarks,
)

ASPECTS = [16 / 9, 4 / 3, 1.0]


def _length(a, b):
    return math.dist(a, b)


class TestRoundTrip:
    @pytest.mark.parametrize("aspect", ASPECTS)
    @pytest.mark.parametrize("left,right", [(0.0, 0.0), (40.0, 20.0), (95.0, 120.0)])
    def test_knees_survive_the_trip_through_the_camera(self, left, right, aspect):
        lm = synthetic_landmarks(encoder_pose(left, right), aspect)
        pose = pose_from_landmarks(lm, aspect)
        assert knee_flexion_deg(pose, "left") == pytest.approx(left, abs=0.01)
        assert knee_flexion_deg(pose, "right") == pytest.approx(right, abs=0.01)

    def test_every_direction_is_recovered(self):
        original = encoder_pose(60.0, 30.0)
        pose = pose_from_landmarks(synthetic_landmarks(original, 16 / 9), 16 / 9)
        for role in ("left", "right"):
            for field in ("thigh", "shank", "foot", "upper_arm", "forearm"):
                assert getattr(pose, field)[role] == pytest.approx(getattr(original, field)[role],
                                                                   abs=1e-6)
        assert pose.up == pytest.approx(original.up, abs=1e-6)
        assert pose.lateral == pytest.approx(original.lateral, abs=1e-6)
        assert pose.nose == pytest.approx(original.nose, abs=1e-6)

    def test_a_person_facing_left_has_the_same_knee_angles(self):
        lm = synthetic_landmarks(encoder_pose(70.0, 10.0), 16 / 9, facing=-1.0)
        pose = pose_from_landmarks(lm, 16 / 9)
        assert knee_flexion_deg(pose, "left") == pytest.approx(70.0, abs=0.01)
        assert pose.nose[0] < 0  # and the figure looks to the left like the person

    def test_a_person_turned_towards_the_camera_gets_a_sideways_hip_line(self):
        facing_camera = dataclasses.replace(encoder_pose(0.0, 0.0), lateral=(1.0, 0.0, 0.0))
        pose = pose_from_landmarks(synthetic_landmarks(facing_camera), 16 / 9)
        assert pose.lateral == pytest.approx((1.0, 0.0, 0.0), abs=1e-6)
        assert abs(vdot(pose.lateral, pose.up)) < 1e-9


class TestMissingData:
    def test_no_person_or_a_short_list_gives_no_pose(self):
        assert pose_from_landmarks(None, 1.0) is None
        assert pose_from_landmarks([(0.5, 0.5, 0.0, 0.9)] * (LANDMARK_COUNT - 1), 1.0) is None

    def test_a_hidden_knee_keeps_the_previous_direction(self):
        previous = encoder_pose(80.0, 0.0)
        lm = synthetic_landmarks(encoder_pose(0.0, 0.0))
        x, y, z, _ = lm[L_KNEE]
        lm[L_KNEE] = (x, y, z, 0.0)  # the detector lost the left knee
        pose = pose_from_landmarks(lm, 16 / 9, previous)
        assert pose.thigh["left"] == pytest.approx(previous.thigh["left"])
        assert pose.shank["left"] == pytest.approx(previous.shank["left"])
        assert knee_flexion_deg(pose, "right") == pytest.approx(0.0, abs=0.01)

    def test_nothing_visible_falls_back_to_a_standing_figure(self):
        lm = [(0.3, 0.3, 0.0, 0.0)] * LANDMARK_COUNT
        pose = pose_from_landmarks(lm, 16 / 9)
        assert knee_flexion_deg(pose, "left") == pytest.approx(0.0, abs=0.01)


class TestFixedBodySize:
    def test_noisy_landmarks_bend_the_limbs_but_never_stretch_them(self):
        rng = random.Random(3)
        lm = [(rng.random(), rng.random(), rng.uniform(-0.5, 0.5), 0.9)
              for _ in range(LANDMARK_COUNT)]
        j = pose_joints(pose_from_landmarks(lm, 16 / 9))
        for role in ("left", "right"):
            assert _length(j[f"{role}_hip"], j[f"{role}_knee"]) == pytest.approx(THIGH)
            assert _length(j[f"{role}_knee"], j[f"{role}_ankle"]) == pytest.approx(SHANK)

    def test_the_figure_is_built_around_the_origin_whatever_the_frame_position(self):
        a = pose_from_landmarks(synthetic_landmarks(encoder_pose(30.0, 30.0)), 16 / 9)
        shifted = [(x + 0.2, y - 0.1, z, v) for x, y, z, v in
                   synthetic_landmarks(encoder_pose(30.0, 30.0))]
        b = pose_from_landmarks(shifted, 16 / 9)
        assert pose_joints(a)["left_ankle"] == pytest.approx(pose_joints(b)["left_ankle"])

    def test_parts_can_be_built_from_a_camera_pose(self):
        bones, balls = pose_parts(pose_from_landmarks(
            synthetic_landmarks(encoder_pose(50.0, 50.0)), 16 / 9))
        assert {b.role for b in bones} >= {"left", "right", "shirt", "pants", "skin"}
        assert balls


class TestSmoothing:
    def test_weight_one_follows_at_once_and_zero_never_moves(self):
        a, b = encoder_pose(0.0, 0.0), encoder_pose(90.0, 90.0)
        assert knee_flexion_deg(blend_poses(a, b, 1.0), "left") == pytest.approx(90.0, abs=0.01)
        assert knee_flexion_deg(blend_poses(a, b, 0.0), "left") == pytest.approx(0.0, abs=0.01)

    def test_tracker_moves_part_of_the_way_and_then_converges(self):
        tracker = PoseTracker(smoothing=0.5)
        straight = synthetic_landmarks(encoder_pose(0.0, 0.0))
        bent = synthetic_landmarks(encoder_pose(90.0, 90.0))
        tracker.update(straight, 16 / 9)
        first = knee_flexion_deg(tracker.update(bent, 16 / 9), "left")
        assert 20.0 < first < 70.0
        for _ in range(12):
            pose = tracker.update(bent, 16 / 9)
        assert knee_flexion_deg(pose, "left") == pytest.approx(90.0, abs=0.5)

    def test_first_frame_is_not_smoothed_and_lost_frames_keep_the_state(self):
        tracker = PoseTracker()
        assert tracker.update(None, 16 / 9) is None
        pose = tracker.update(synthetic_landmarks(encoder_pose(45.0, 45.0)), 16 / 9)
        assert knee_flexion_deg(pose, "left") == pytest.approx(45.0, abs=0.01)
        assert tracker.update(None, 16 / 9) is None
        again = tracker.update(synthetic_landmarks(encoder_pose(45.0, 45.0)), 16 / 9)
        assert knee_flexion_deg(again, "left") == pytest.approx(45.0, abs=0.01)

    def test_reset_forgets_the_state(self):
        tracker = PoseTracker(smoothing=0.1)
        tracker.update(synthetic_landmarks(encoder_pose(90.0, 90.0)), 16 / 9)
        tracker.reset()
        pose = tracker.update(synthetic_landmarks(encoder_pose(0.0, 0.0)), 16 / 9)
        assert knee_flexion_deg(pose, "left") == pytest.approx(0.0, abs=0.01)


class TestDepthGain:
    def _leg_towards_the_camera(self):
        lm = synthetic_landmarks(encoder_pose(0.0, 0.0))
        x, y, z, v = lm[L_KNEE]
        lm[L_KNEE] = (x, y, z - 0.05, v)  # the knee is nearer to the camera than the hip
        return lm

    def test_zero_gain_ignores_the_depth_of_the_landmarks(self):
        pose = pose_from_landmarks(self._leg_towards_the_camera(), 16 / 9, depth_gain=0.0)
        assert pose.thigh["left"][2] == pytest.approx(0.0, abs=1e-9)

    def test_full_gain_uses_it_and_the_tracker_uses_less(self):
        lm = self._leg_towards_the_camera()
        full = pose_from_landmarks(lm, 16 / 9, depth_gain=1.0).thigh["left"][2]
        tracked = PoseTracker().update(lm, 16 / 9).thigh["left"][2]
        assert full > 0.0
        assert 0.0 < tracked < full


def _with_leg_visibility(landmarks, indices, visibility):
    out = list(landmarks)
    for i in indices:
        x, y, z, _ = out[i]
        out[i] = (x, y, z, visibility)
    return out


def _below_the_frame(landmarks, indices):
    """The joints are pushed below the bottom edge: out of the picture, guessed by the detector."""
    out = list(landmarks)
    for i in indices:
        x, _y, z, vis = out[i]
        out[i] = (x, 1.3, z, vis)
    return out


BOTH_LEGS = (L_HIP, L_KNEE, L_ANKLE, R_HIP, R_KNEE, R_ANKLE)


class TestUnseenLegs:
    def test_a_poorly_seen_leg_is_not_followed(self):
        lm = _with_leg_visibility(synthetic_landmarks(encoder_pose(70.0, 70.0)), BOTH_LEGS,
                                  LEG_MIN_VISIBILITY - 0.05)
        assert not leg_is_seen(lm, "left")
        pose = pose_from_landmarks(lm, 16 / 9)  # no previous pose: standing
        assert knee_flexion_deg(pose, "left") == pytest.approx(0.0, abs=0.01)

    def test_a_leg_outside_the_frame_is_not_followed_even_if_the_detector_is_sure(self):
        lm = _below_the_frame(synthetic_landmarks(encoder_pose(70.0, 70.0)), (L_ANKLE,))
        assert lm[L_ANKLE][3] > 0.9  # the detector reports a high visibility for the guess
        assert leg_out_of_frame(lm, "left") and not leg_is_seen(lm, "left")
        assert not leg_out_of_frame(lm, "right") and leg_is_seen(lm, "right")

    def test_a_clearly_seen_leg_is_followed(self):
        lm = synthetic_landmarks(encoder_pose(70.0, 70.0))
        assert leg_is_seen(lm, "right")
        assert knee_flexion_deg(pose_from_landmarks(lm, 16 / 9), "right") == pytest.approx(
            70.0, abs=0.5)

    def test_one_missing_joint_makes_the_whole_leg_unseen(self):
        lm = _with_leg_visibility(synthetic_landmarks(encoder_pose(0.0, 0.0)), (L_ANKLE,), 0.1)
        assert not leg_is_seen(lm, "left")
        assert leg_is_seen(lm, "right")

    def test_no_landmarks_means_no_legs(self):
        assert not leg_is_seen(None, "left")
        assert not leg_out_of_frame(None, "left")

    def test_a_leg_out_of_the_frame_is_held_then_eases_back_to_standing(self):
        tracker = PoseTracker(smoothing=1.0, depth_gain=1.0)
        seen = synthetic_landmarks(encoder_pose(80.0, 80.0))
        lost = _below_the_frame(seen, BOTH_LEGS)
        tracker.update(seen, 16 / 9, now=0.0)
        assert knee_flexion_deg(tracker.update(lost, 16 / 9, now=0.1), "left") \
            == pytest.approx(80.0, abs=0.5)
        held = tracker.update(lost, 16 / 9, now=0.1 + LEG_HOLD_S - 0.05)
        assert knee_flexion_deg(held, "left") == pytest.approx(80.0, abs=0.5)
        back = None
        for step in range(1, 21):  # frames 0.1 s apart across the easing time
            back = tracker.update(lost, 16 / 9, now=0.1 + LEG_HOLD_S + LEG_EASE_S * step / 10)
        assert knee_flexion_deg(back, "left") == pytest.approx(0.0, abs=1.5)

    def test_a_hidden_leg_inside_the_frame_never_stands_up_by_itself(self):
        """A squatting person: hips behind the knees, but nothing is out of the picture."""
        tracker = PoseTracker(smoothing=1.0, depth_gain=1.0)
        seen = synthetic_landmarks(encoder_pose(80.0, 80.0))
        hidden = _with_leg_visibility(seen, BOTH_LEGS, 0.1)
        tracker.update(seen, 16 / 9, now=0.0)
        pose = None
        for step in range(1, 100):  # almost 10 seconds
            pose = tracker.update(hidden, 16 / 9, now=step * 0.1)
        assert knee_flexion_deg(pose, "left") == pytest.approx(80.0, abs=0.5)
        assert knee_flexion_deg(pose, "right") == pytest.approx(80.0, abs=0.5)

    def test_it_eases_gradually_not_in_one_jump(self):
        tracker = PoseTracker(smoothing=1.0, depth_gain=1.0)
        seen = synthetic_landmarks(encoder_pose(80.0, 80.0))
        lost = _below_the_frame(seen, BOTH_LEGS)
        tracker.update(seen, 16 / 9, now=0.0)
        angles = []
        for step in range(1, 31):  # frames 0.1 s apart, 3 s in all
            pose = tracker.update(lost, 16 / 9, now=step * 0.1)
            angles.append(knee_flexion_deg(pose, "left"))
        assert angles[0] == pytest.approx(80.0, abs=0.5)  # held at first
        assert all(a >= b - 1e-6 for a, b in zip(angles, angles[1:]))  # never goes up again
        assert any(5.0 < a < 75.0 for a in angles)  # passes through the middle
        assert angles[-1] < 1.5

    def test_a_leg_that_is_seen_again_follows_the_camera_at_once(self):
        tracker = PoseTracker(smoothing=1.0, depth_gain=1.0)
        seen = synthetic_landmarks(encoder_pose(80.0, 80.0))
        lost = _below_the_frame(seen, BOTH_LEGS)
        tracker.update(seen, 16 / 9, now=0.0)
        for step in range(1, 40):
            tracker.update(lost, 16 / 9, now=step * 0.1)  # long enough to be fully upright
        back = tracker.update(seen, 16 / 9, now=4.2)
        assert knee_flexion_deg(back, "left") == pytest.approx(80.0, abs=0.5)

    def test_only_the_leg_out_of_the_frame_eases_back(self):
        tracker = PoseTracker(smoothing=1.0, depth_gain=1.0)
        seen = synthetic_landmarks(encoder_pose(80.0, 80.0))
        left_lost = _below_the_frame(seen, (L_HIP, L_KNEE, L_ANKLE))
        tracker.update(seen, 16 / 9, now=0.0)
        pose = None
        for step in range(1, 40):
            pose = tracker.update(left_lost, 16 / 9, now=step * 0.1)
        assert knee_flexion_deg(pose, "left") == pytest.approx(0.0, abs=1.5)
        assert knee_flexion_deg(pose, "right") == pytest.approx(80.0, abs=0.5)

    def test_reset_forgets_the_loss_timer(self):
        tracker = PoseTracker()
        lost = _below_the_frame(synthetic_landmarks(encoder_pose(0.0, 0.0)), BOTH_LEGS)
        tracker.update(lost, 16 / 9, now=0.0)
        assert tracker._lost_since["left"] is not None
        tracker.reset()
        assert tracker._lost_since == {"left": None, "right": None}


class TestTrunkOutOfFrame:
    LEANING = dataclasses.replace(encoder_pose(0.0, 0.0), up=(0.6, -0.8, 0.0))

    def test_hips_below_the_frame_keep_the_last_trunk_direction(self):
        lm = _below_the_frame(synthetic_landmarks(encoder_pose(0.0, 0.0)), (L_HIP, R_HIP))
        pose = pose_from_landmarks(lm, 16 / 9, self.LEANING)
        assert pose.up == pytest.approx(self.LEANING.up)

    def test_a_trunk_seen_in_the_frame_still_follows_the_camera(self):
        lm = synthetic_landmarks(encoder_pose(0.0, 0.0))
        pose = pose_from_landmarks(lm, 16 / 9, self.LEANING)
        assert pose.up == pytest.approx((0.0, -1.0, 0.0), abs=1e-6)

    def test_one_hip_inside_the_frame_is_enough(self):
        lm = _below_the_frame(synthetic_landmarks(encoder_pose(0.0, 0.0)), (L_HIP,))
        pose = pose_from_landmarks(lm, 16 / 9, self.LEANING)
        assert pose.up != pytest.approx(self.LEANING.up)  # it follows the visible hip

    def test_shoulders_outside_the_frame_keep_the_last_trunk_direction(self):
        lm = synthetic_landmarks(encoder_pose(0.0, 0.0))
        lm = _below_the_frame(lm, (11, 12))  # both shoulders
        pose = pose_from_landmarks(lm, 16 / 9, self.LEANING)
        assert pose.up == pytest.approx(self.LEANING.up)

    def test_without_any_previous_pose_the_trunk_stands_upright(self):
        lm = _below_the_frame(synthetic_landmarks(encoder_pose(0.0, 0.0)), (L_HIP, R_HIP))
        assert pose_from_landmarks(lm, 16 / 9).up == pytest.approx((0.0, -1.0, 0.0))
