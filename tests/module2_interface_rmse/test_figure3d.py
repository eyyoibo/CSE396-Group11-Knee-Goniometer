"""Tests for the pure 3D geometry of module2_interface_rmse.src.figure3d."""

import math
from dataclasses import replace

import pytest

from module2_interface_rmse.src.figure3d import (
    DEFAULT_PITCH_DEG,
    DEFAULT_YAW_DEG,
    HEAD_RADIUS,
    HIP_HALF_WIDTH,
    MAX_DRAG_KNEE_DEG,
    MAX_PITCH_DEG,
    MAX_ZOOM,
    MIN_PITCH_DEG,
    MIN_ZOOM,
    SHANK,
    SOLE_GAP,
    THIGH,
    Camera3D,
    body_height,
    distance_to_segment,
    figure_parts,
    figure_pivot,
    floor_lines,
    ground_offset,
    ground_y,
    grounded_pose_parts,
    knee_angle_from_screen,
    leg_points,
    leg_points_3d,
    encoder_pose,
    pose_joints,
    shadow_bones,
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


class TestDistanceToSegment:
    def test_perpendicular_distance(self):
        assert distance_to_segment((5, 3), (0, 0), (10, 0)) == pytest.approx(3.0)

    def test_beyond_the_end_uses_the_end_point(self):
        assert distance_to_segment((13, 4), (0, 0), (10, 0)) == pytest.approx(5.0)

    def test_zero_length_segment(self):
        assert distance_to_segment((3, 4), (0, 0), (0, 0)) == pytest.approx(5.0)


def _camera(yaw=0.0, pitch=0.0, sitting=False):
    cam = Camera3D()
    cam.yaw_deg, cam.pitch_deg = yaw, pitch
    cam.scale, cam.center, cam.pivot = 100.0, (200.0, 200.0), figure_pivot(sitting)
    return cam


class TestCamera:
    def test_pivot_is_projected_to_the_screen_center(self):
        cam = _camera(yaw=40.0, pitch=20.0)
        p = cam.project(cam.pivot)
        assert (p.x, p.y) == pytest.approx((200.0, 200.0))
        assert p.scale == pytest.approx(1.0)

    def test_side_view_keeps_the_2d_layout(self):
        cam = _camera()
        a = cam.project((0.0, 0.0, 0.0))
        b = cam.project((1.0, 1.0, 0.0))
        assert b.x > a.x and b.y > a.y  # forward is to the right, down is down

    def test_turning_90_degrees_makes_forward_point_away(self):
        cam = _camera(yaw=90.0)
        near = cam.project((-1.0, 0.0, 0.0))  # behind the body: now towards the viewer
        far = cam.project((1.0, 0.0, 0.0))  # in front of the body: now away from the viewer
        assert far.depth > near.depth
        assert far.scale < near.scale  # perspective: farther is smaller

    def test_near_side_moves_right_when_dragging_right(self):
        cam = _camera()
        before = cam.project((0.0, 0.0, 1.0)).x
        cam.orbit(30.0, 0.0)
        assert cam.project((0.0, 0.0, 1.0)).x > before

    def test_looking_from_above_puts_the_feet_farther_than_the_head(self):
        cam = _camera(pitch=45.0)
        head = cam.project((0.0, -1.0, 0.0))
        feet = cam.project((0.0, 1.0, 0.0))
        assert feet.depth > head.depth  # from above, the feet are farther away

    def test_pitch_and_zoom_are_limited(self):
        cam = Camera3D()
        cam.orbit(0.0, 10000.0)
        assert cam.pitch_deg == MAX_PITCH_DEG
        cam.orbit(0.0, -10000.0)
        assert cam.pitch_deg == MIN_PITCH_DEG
        cam.zoom_by(1000.0)
        assert cam.zoom == MAX_ZOOM
        cam.zoom_by(1e-6)
        assert cam.zoom == MIN_ZOOM

    def test_yaw_wraps_around(self):
        cam = Camera3D()
        cam.yaw_deg = 170.0
        cam.orbit(40.0, 0.0, deg_per_px=1.0)
        assert -180.0 <= cam.yaw_deg < 180.0
        assert cam.yaw_deg == pytest.approx(-150.0)

    def test_reset_view_restores_defaults(self):
        cam = Camera3D()
        cam.orbit(80.0, 30.0)
        cam.zoom_by(2.0)
        cam.reset_view()
        assert (cam.yaw_deg, cam.pitch_deg, cam.zoom) == (DEFAULT_YAW_DEG, DEFAULT_PITCH_DEG, 1.0)


class TestFigureParts:
    def test_legs_are_separated_sideways_and_share_the_knee_plane(self):
        left = leg_points_3d(HIP_HALF_WIDTH, 30.0)
        right = leg_points_3d(-HIP_HALF_WIDTH, 30.0)
        for joint in ("hip", "knee", "ankle", "toe"):
            assert left[joint][0] == pytest.approx(right[joint][0])
            assert left[joint][1] == pytest.approx(right[joint][1])
            assert left[joint][2] == pytest.approx(-right[joint][2])

    def test_each_leg_follows_its_own_knee_angle(self):
        bones, _ = figure_parts(0.0, 90.0)
        left = [b for b in bones if b.role == "left"]
        right = [b for b in bones if b.role == "right"]
        assert left[1].b[0] == pytest.approx(0.0)  # straight: ankle under the hip
        assert right[1].b[0] < -0.5  # bent: ankle swings back

    def test_shank_length_is_kept(self):
        bones, _ = figure_parts(70.0, 70.0)
        shank = [b for b in bones if b.role == "left"][1]
        d = math.dist(shank.a, shank.b)
        assert d == pytest.approx(SHANK)

    def test_camera_leg_only_appears_with_a_side_and_a_knee(self):
        assert not [b for b in figure_parts(0, 0)[0] if b.role == "camera"]
        assert not [b for b in figure_parts(0, 0, False, "left")[0] if b.role == "camera"]
        cam = [b for b in figure_parts(0, 0, False, "left", 20.0, 5.0)[0] if b.role == "camera"]
        assert cam and all(b.dashed for b in cam)
        assert all(b.a[2] > HIP_HALF_WIDTH for b in cam)  # outside the left leg

    def test_camera_leg_goes_to_the_matching_side(self):
        cam = [b for b in figure_parts(0, 0, False, "right", 20.0, 0.0)[0] if b.role == "camera"]
        assert all(b.a[2] < -HIP_HALF_WIDTH for b in cam)

    def test_camera_ankle_only_tilts_the_matching_encoder_leg_foot(self):
        flat = figure_parts(0.0, 0.0, False, "left", 0.0, 0.0)[0]
        tilted = figure_parts(0.0, 0.0, False, "left", 0.0, 30.0)[0]

        def foot(bones, role):
            return [b for b in bones if b.role == role][2].b

        assert foot(tilted, "left") != pytest.approx(foot(flat, "left"))
        assert foot(tilted, "right") == pytest.approx(foot(flat, "right"))

    def test_nan_knees_draw_straight_legs(self):
        bones, _ = figure_parts(math.nan, math.nan)
        for role in ("left", "right"):
            leg = [b for b in bones if b.role == role]
            assert leg[1].b[1] == pytest.approx(THIGH + SHANK)

    def test_seat_only_when_sitting(self):
        assert not [b for b in figure_parts(0, 0, False)[0] if b.role == "seat"]
        assert len([b for b in figure_parts(0, 0, True)[0] if b.role == "seat"]) == 4

    def test_floor_is_below_the_feet_and_shadows_lie_on_it(self):
        for sitting in (False, True):
            y = ground_y(sitting)
            bones, _ = figure_parts(0.0, 0.0, sitting)
            assert max(b.b[1] for b in bones if b.role in ("left", "right")) < y
            assert all(a[1] == y and b[1] == y for a, b in floor_lines(sitting))
            assert all(s.a[1] == y and s.b[1] == y for s in shadow_bones(bones, sitting))

    def test_legs_are_about_half_of_the_body_height(self):
        ratio = (THIGH + SHANK + SOLE_GAP) / body_height(False)
        assert 0.45 < ratio < 0.55

    def test_limbs_taper_towards_the_ends(self):
        bones, _ = figure_parts(0.0, 0.0)
        thigh, shank, foot = [b for b in bones if b.role == "left"]
        assert thigh.width > thigh.width_end >= shank.width > shank.width_end
        assert foot.part == "foot"

    def test_the_head_has_a_nose_on_the_front(self):
        _, balls = figure_parts(0.0, 0.0)
        head = next(b for b in balls if b.radius == HEAD_RADIUS)
        nose = next(b for b in balls if b.role == "skin" and b.center[0] > head.center[0])
        assert nose.radius < HEAD_RADIUS / 2

    def test_figure_fits_between_head_and_floor(self):
        for sitting in (False, True):
            assert body_height(sitting) > 2.0
            assert figure_pivot(sitting)[1] < ground_y(sitting)


class TestKneeAngleFromScreen:
    @pytest.mark.parametrize("sitting", [False, True])
    @pytest.mark.parametrize("yaw,pitch", [(0.0, 0.0), (35.0, 12.0), (-60.0, 30.0), (120.0, 5.0)])
    @pytest.mark.parametrize("angle", [0.0, 30.0, 90.0, 120.0])
    def test_inverts_the_projection_from_any_view(self, angle, yaw, pitch, sitting):
        cam = _camera(yaw, pitch, sitting)
        x, y = leg_points((0, 0), THIGH, SHANK, 0.3, angle, 0.0, sitting)["ankle"]
        p = cam.project((x, y, HIP_HALF_WIDTH))
        got = knee_angle_from_screen(cam, HIP_HALF_WIDTH, (p.x, p.y), sitting)
        assert got == pytest.approx(angle, abs=0.1)

    def test_pointer_in_front_of_the_body_is_a_straight_leg(self):
        cam = _camera()
        knee = cam.project((0.0, THIGH, HIP_HALF_WIDTH))
        assert knee_angle_from_screen(cam, HIP_HALF_WIDTH, (knee.x + 150, knee.y + 20)) == 0.0

    def test_pointer_high_above_the_knee_gives_the_maximum_bend(self):
        cam = _camera()
        knee = cam.project((0.0, THIGH, HIP_HALF_WIDTH))
        got = knee_angle_from_screen(cam, HIP_HALF_WIDTH, (knee.x, knee.y - 300))
        assert got == MAX_DRAG_KNEE_DEG


def _lowest_foot_point(parts):
    bones, _balls = parts
    return max(max(b.a[1], b.b[1]) for b in bones if b.role in ("left", "right"))


class TestGroundContact:
    def test_a_straight_upright_figure_is_not_moved(self):
        assert ground_offset(encoder_pose(0.0, 0.0)) == pytest.approx(0.0, abs=1e-9)

    def test_bent_knees_lower_the_hips_so_the_feet_stay_on_the_floor(self):
        pose = encoder_pose(90.0, 90.0)
        assert ground_offset(pose) > 0.3
        lowest = _lowest_foot_point(grounded_pose_parts(pose))
        assert lowest == pytest.approx(_lowest_foot_point(grounded_pose_parts(
            encoder_pose(0.0, 0.0))), abs=0.1)  # the sole bottoms line up

    def test_a_lifted_leg_does_not_pull_the_body_down(self):
        # the right leg stands straight, the left one is bent: the right foot is the lowest
        assert ground_offset(encoder_pose(90.0, 0.0)) == pytest.approx(0.0, abs=1e-9)

    def test_the_lowest_ankle_or_toe_always_reaches_the_floor_level(self):
        floor = max(pose_joints(encoder_pose(0.0, 0.0))[f"{r}_{k}"][1]
                    for r in ("left", "right") for k in ("ankle", "toe"))
        for knee in (0.0, 30.0, 60.0, 100.0):
            pose = encoder_pose(knee, knee)
            joints = pose_joints(pose)
            low = max(joints[f"{r}_{k}"][1] for r in ("left", "right") for k in ("ankle", "toe"))
            assert low + ground_offset(pose) == pytest.approx(floor)

    def test_the_whole_body_moves_by_the_same_amount(self):
        pose = encoder_pose(80.0, 80.0)
        dy = ground_offset(pose)
        plain, grounded = figure_parts(80.0, 80.0)[0], grounded_pose_parts(pose)[0]
        head_plain = next(b for b in plain if b.role == "skin")
        head_grounded = next(b for b in grounded if b.role == "skin")
        assert head_grounded.a[1] - head_plain.a[1] == pytest.approx(dy)
        assert head_grounded.a[0] == head_plain.a[0]
        assert replace(head_grounded, a=head_plain.a, b=head_plain.b) == head_plain
