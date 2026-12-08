"""
Tests for body_motion.py: world landmarks in one body frame, visibility hysteresis,
time-based smoothing, hold-then-rest, root/ground and the encoder knee override.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math

import pytest

from module2_interface_rmse.src.body_motion import (
    HOLD_S,
    L_ANKLE,
    L_HEEL,
    L_HIP,
    L_KNEE,
    L_SHOULDER,
    LANDMARK_COUNT,
    R_ANKLE,
    R_HIP,
    R_KNEE,
    REST_POSE,
    BodyMotion,
    OneEuroFilter,
    VisibilityGate,
    knee_flexion_deg,
    set_knee_flexion,
    synthetic_world_landmarks,
    to_scene,
)


def image_landmarks(visibility=0.95, x=0.5):
    """Normalized landmarks of a person standing in the middle of the frame."""
    out = []
    for i in range(LANDMARK_COUNT):
        px, py, _pz = REST_POSE[i]
        out.append((x + px * 0.2, 0.55 - py * 0.4, 0.0, visibility))
    return out


def flexion(points, side):
    h, k, a = (L_HIP, L_KNEE, L_ANKLE) if side == "left" else (R_HIP, R_KNEE, R_ANKLE)
    return knee_flexion_deg(points[h], points[k], points[a])


class TestVisibilityGate:
    def test_hysteresis(self):
        gate = VisibilityGate()
        assert not gate.update(0.45)  # below the "on" threshold 0.5
        assert gate.update(0.55)
        assert gate.update(0.35)  # between 0.3 and 0.5: stays seen
        assert not gate.update(0.25)
        assert not gate.update(0.45)  # and must climb past 0.5 again

    def test_a_flickering_landmark_does_not_toggle(self):
        gate = VisibilityGate()
        gate.update(0.9)
        states = [gate.update(v) for v in (0.45, 0.4, 0.48, 0.35, 0.42)]
        assert all(states)


class TestOneEuroFilter:
    def test_still_input_is_smoothed_and_fast_input_follows(self):
        slow, fast = OneEuroFilter(), OneEuroFilter()
        for k in range(30):
            slow.update(0.0, 1 / 30)
            fast.update(0.0, 1 / 30)
        jitter = abs(slow.update(0.01, 1 / 30))
        assert jitter < 0.01 * 0.6  # a tiny step is damped
        moved = [fast.update(1.0, 1 / 30) for _ in range(5)][-1]
        assert moved > 0.9  # a big, fast step is followed within a few frames

    def test_result_does_not_depend_on_the_frame_rate(self):
        a, b = OneEuroFilter(), OneEuroFilter()
        a.update(0.0, 0.01)
        b.update(0.0, 0.01)
        for _ in range(30):  # one second at 30 Hz
            ya = a.update(0.3, 1 / 30)
        for _ in range(60):  # one second at 60 Hz
            yb = b.update(0.3, 1 / 60)
        assert ya == pytest.approx(yb, abs=0.02)


class TestWorldFrame:
    def test_to_scene_axes(self):
        # MediaPipe: y down, z grows away from the camera -> scene: y up, z towards the camera
        assert to_scene((0.1, 0.2, 0.3)) == pytest.approx((0.1, -0.2, -0.3))

    def test_tracking_uses_world_lengths_not_image_position(self):
        world = synthetic_world_landmarks()
        motion = BodyMotion(knees_from_encoders=False)
        left = motion.update(0.0, image_landmarks(x=0.3), world, 16 / 9)
        right = BodyMotion(knees_from_encoders=False).update(
            0.0, image_landmarks(x=0.7), world, 16 / 9)
        thigh = lambda f: math.dist(f.points[L_HIP], f.points[L_KNEE])  # noqa: E731
        assert thigh(left) == pytest.approx(thigh(right), abs=1e-6)
        assert left.state == "tracking"

    def test_root_follows_the_person_sideways(self):
        motion = BodyMotion(knees_from_encoders=False)
        world = synthetic_world_landmarks()
        motion.update(0.0, image_landmarks(x=0.5), world, 16 / 9)
        for k in range(1, 40):
            frame = motion.update(k / 30, image_landmarks(x=0.7), world, 16 / 9)
        # the person walked to the image right: the figure moves to the right of the view
        # (the scene's +x), the same way as in the camera picture
        assert frame.root[0] > 0.1


class TestStanceLock:
    def test_hip_jitter_does_not_move_the_planted_figure(self):
        motion = BodyMotion(knees_from_encoders=False)
        world = synthetic_world_landmarks()
        roots = []
        for k in range(60):
            x = 0.5 + (0.004 if k % 2 else -0.004)  # about 1 cm of wobble in the picture
            roots.append(motion.update(k / 30, image_landmarks(x=x), world, 16 / 9).root[0])
        assert max(roots) - min(roots) < 1e-6

    def test_a_real_step_sideways_is_followed_without_a_jump(self):
        motion = BodyMotion(knees_from_encoders=False)
        world = synthetic_world_landmarks()
        motion.update(0.0, image_landmarks(x=0.5), world, 16 / 9)
        roots = [motion.update(k / 30, image_landmarks(x=0.6), world, 16 / 9).root[0]
                 for k in range(1, 90)]
        steps = [abs(b - a) for a, b in zip(roots, roots[1:])]
        assert roots[-1] > 0.1 and max(steps) < 0.1


class TestKneeHinge:
    @pytest.mark.parametrize("deg", [0.0, 5.0, 45.0, 90.0, 135.0, 160.0])
    def test_flexion_matches_the_request(self, deg):
        pts = [REST_POSE[i] for i in range(LANDMARK_COUNT)]
        set_knee_flexion(pts, "left", deg)
        assert flexion(pts, "left") == pytest.approx(deg, abs=0.5)

    def test_clamped_to_the_hinge_range(self):
        pts = [REST_POSE[i] for i in range(LANDMARK_COUNT)]
        set_knee_flexion(pts, "right", 200.0)
        assert flexion(pts, "right") == pytest.approx(160.0, abs=0.5)
        set_knee_flexion(pts, "right", -30.0)
        assert flexion(pts, "right") == pytest.approx(0.0, abs=0.5)

    def test_knee_bends_backwards_and_segments_keep_their_length(self):
        pts = [REST_POSE[i] for i in range(LANDMARK_COUNT)]
        shank = math.dist(pts[L_KNEE], pts[L_ANKLE])
        heel_offset = math.dist(pts[L_ANKLE], pts[L_HEEL])
        set_knee_flexion(pts, "left", 90.0)
        assert pts[L_ANKLE][2] < pts[L_KNEE][2]  # behind the knee (away from the camera)
        assert math.dist(pts[L_KNEE], pts[L_ANKLE]) == pytest.approx(shank)
        assert math.dist(pts[L_ANKLE], pts[L_HEEL]) == pytest.approx(heel_offset)

    def test_encoder_knee_equals_input_within_one_degree(self):
        world = synthetic_world_landmarks(10.0, 20.0)  # the camera sees something else
        motion = BodyMotion(knees_from_encoders=True)
        frame = None
        for k in range(30):
            frame = motion.update(k / 30, image_landmarks(), world, 16 / 9, (73.0, 41.0))
        assert flexion(frame.points, "left") == pytest.approx(73.0, abs=1.0)
        assert flexion(frame.points, "right") == pytest.approx(41.0, abs=1.0)

    def test_camera_knees_when_the_encoder_option_is_off(self):
        world = synthetic_world_landmarks(60.0, 30.0)
        motion = BodyMotion(knees_from_encoders=False)
        frame = None
        for k in range(120):
            frame = motion.update(k / 30, image_landmarks(), world, 16 / 9, (10.0, 10.0))
        assert flexion(frame.points, "left") == pytest.approx(60.0, abs=3.0)


class TestHoldAndRest:
    def test_a_lost_person_is_held_for_one_second_then_eases_to_rest(self):
        motion = BodyMotion(knees_from_encoders=False)
        world = synthetic_world_landmarks(90.0, 90.0)
        for k in range(60):
            frame = motion.update(k / 30, image_landmarks(), world, 16 / 9)
        t = 2.0
        held = frame.points[L_ANKLE]
        frame = motion.update(t + 0.5 * HOLD_S, None, None, 16 / 9)
        assert frame.state == "resting"
        assert frame.points[L_ANKLE][0] == pytest.approx(held[0], abs=0.01)  # still held
        for k in range(1, 200):  # five seconds later
            frame = motion.update(t + 0.5 * HOLD_S + k / 30, None, None, 16 / 9)
        assert flexion(frame.points, "left") < 3.0  # back to a straight, standing leg
        # the rest pose is in the body frame: left stays on +x, the pelvis above the feet
        assert frame.points[L_HIP][0] > 0.0 > frame.points[R_HIP][0]
        assert frame.points[L_SHOULDER][1] > frame.points[L_HIP][1]

    def test_a_joint_outside_the_picture_is_not_followed(self):
        motion = BodyMotion(knees_from_encoders=False)
        world = synthetic_world_landmarks()
        lm = image_landmarks()
        lm[L_ANKLE] = (0.5, 1.2, 0.0, 0.95)  # visible but below the picture edge
        frame = motion.update(0.0, lm, world, 16 / 9)
        assert not frame.seen[L_ANKLE]
        assert frame.state == "holding"

    def test_flickering_visibility_does_not_move_the_joint(self):
        motion = BodyMotion(knees_from_encoders=False)
        world = synthetic_world_landmarks(40.0, 40.0)
        for k in range(30):
            motion.update(k / 30, image_landmarks(), world, 16 / 9)
        before = motion.update(1.0, image_landmarks(), world, 16 / 9).points[L_KNEE]
        for k, vis in enumerate((0.45, 0.4, 0.35, 0.45), start=1):
            frame = motion.update(1.0 + k / 30, image_landmarks(vis), world, 16 / 9)
        assert math.dist(frame.points[L_KNEE], before) < 0.01


class TestGround:
    def test_the_lowest_foot_stands_on_the_floor(self):
        motion = BodyMotion(knees_from_encoders=False)
        for k, deg in enumerate((0.0, 60.0, 100.0, 100.0, 100.0, 100.0, 100.0, 100.0)):
            frame = motion.update(k / 30, image_landmarks(),
                                  synthetic_world_landmarks(deg, 0.0), 16 / 9)
        for _ in range(60):
            frame = motion.update(10.0 + _ / 30, image_landmarks(),
                                  synthetic_world_landmarks(100.0, 0.0), 16 / 9)
        low = min(p[1] for p in frame.points[27:33])
        assert low == pytest.approx(0.0, abs=0.02)

    def test_works_without_world_landmarks(self):
        frame = BodyMotion(knees_from_encoders=False).update(0.0, image_landmarks(), None, 16 / 9)
        assert frame.state == "tracking"
        assert frame.points[L_SHOULDER][1] > frame.points[L_HIP][1]


class TestSyntheticPeople:
    def test_sitting_thighs_are_horizontal_and_shanks_hang_down(self):
        world = synthetic_world_landmarks(90.0, 90.0, sitting=True)
        scene = [to_scene(p) for p in world]
        assert scene[L_KNEE][2] > scene[L_HIP][2] + 0.3  # the knee is in front of the hip
        assert scene[L_KNEE][1] == pytest.approx(scene[L_HIP][1], abs=1e-6)
        assert scene[L_ANKLE][1] < scene[L_KNEE][1] - 0.3  # the shank hangs down
        assert knee_flexion_deg(scene[L_HIP], scene[L_KNEE], scene[L_ANKLE]) == pytest.approx(90.0)

    def test_image_landmarks_put_the_person_in_the_middle(self):
        from module2_interface_rmse.src.body_motion import image_landmarks_from_world
        lm = image_landmarks_from_world(synthetic_world_landmarks(), 16 / 9)
        assert len(lm) == LANDMARK_COUNT
        assert (lm[L_HIP][0] + lm[R_HIP][0]) / 2 == pytest.approx(0.5)
        assert all(0.0 < x < 1.0 and 0.0 < y < 1.0 for x, y, _z, _v in lm)
