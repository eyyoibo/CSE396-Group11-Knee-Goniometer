"""Unit tests for the side panel: leg geometry, panel state and rendering."""

import math

import numpy as np
import pytest

from module3_mediapipe_simulation.src.side_panel import (
    PanelState,
    leg_direction,
    leg_points,
    render_panel,
)

NAN = float("nan")


class TestLegPoints:
    def test_zero_degrees_is_a_straight_leg(self):
        p = leg_points(0.0, (100.0, 100.0), 50.0, 60.0)
        assert p["hip"] == pytest.approx((100.0, 50.0))
        assert p["ankle"] == pytest.approx((100.0, 160.0))

    def test_ninety_degrees_is_horizontal(self):
        p = leg_points(90.0, (100.0, 100.0), 50.0, 60.0, direction=1)
        assert p["ankle"] == pytest.approx((160.0, 100.0))

    def test_direction_mirrors_the_shank_and_foot(self):
        right = leg_points(45.0, (100.0, 100.0), 50.0, 60.0, direction=1)
        left = leg_points(45.0, (100.0, 100.0), 50.0, 60.0, direction=-1)
        for joint in ("ankle", "toe"):
            assert left[joint][0] - 100.0 == pytest.approx(-(right[joint][0] - 100.0))
            assert left[joint][1] == pytest.approx(right[joint][1])

    def test_foot_is_perpendicular_to_the_shank(self):
        p = leg_points(30.0, (0.0, 0.0), 50.0, 60.0)
        shank = np.subtract(p["ankle"], p["knee"])
        foot = np.subtract(p["toe"], p["ankle"])
        assert np.dot(shank, foot) == pytest.approx(0.0, abs=1e-9)


class TestLegDirection:
    def test_shank_bent_right_gives_plus_one(self):
        pixels = {"hip": (100, 0), "knee": (100, 100), "ankle": (180, 120)}
        assert leg_direction(pixels) == 1

    def test_shank_bent_left_gives_minus_one(self):
        pixels = {"hip": (100, 0), "knee": (100, 100), "ankle": (20, 120)}
        assert leg_direction(pixels) == -1

    def test_rotated_leg_keeps_the_bending_side(self):
        # Thigh horizontal (sitting, hip on the left): shank down = bending
        # to the left once the thigh is turned to point up.
        pixels = {"hip": (0, 100), "knee": (100, 100), "ankle": (100, 200)}
        assert leg_direction(pixels) == -1

    def test_straight_leg_gives_none(self):
        pixels = {"hip": (100, 0), "knee": (100, 100), "ankle": (101, 200)}
        assert leg_direction(pixels) is None


class TestPanelState:
    def test_min_max_rom_ignore_nan(self):
        s = PanelState()
        for t, a in enumerate([30.0, NAN, 80.0, 10.0, NAN]):
            s.update(float(t), a)
        assert (s.min_angle, s.max_angle, s.rom) == (10.0, 80.0, 70.0)
        assert math.isnan(s.angle)
        assert s.last_valid_angle == 10.0

    def test_reset_range(self):
        s = PanelState()
        s.update(0.0, 40.0)
        s.reset_range()
        assert math.isnan(s.rom)
        s.update(1.0, 50.0)
        assert (s.min_angle, s.max_angle) == (50.0, 50.0)

    def test_history_keeps_only_the_window(self):
        s = PanelState(history_s=10.0)
        for i in range(301):  # 0 .. 30 s at 10 Hz
            s.update(i / 10.0, 45.0)
        times = [t for t, *_ in s.history]
        assert times[0] == pytest.approx(20.0)
        assert times[-1] == pytest.approx(30.0)

    def test_valid_ratio(self):
        s = PanelState()
        assert s.valid_ratio == 0.0
        for t, a in enumerate([1.0, NAN, 2.0, NAN]):
            s.update(float(t), a)
        assert s.valid_ratio == pytest.approx(0.5)

    def test_leg_change_starts_a_new_range(self):
        s = PanelState()
        s.update(0.0, 20.0, side="right")
        s.update(0.1, 90.0, side="right")
        s.update(0.2, NAN, side="")  # nobody in the frame: not a leg change
        s.update(0.3, 60.0, side="right")
        assert (s.min_angle, s.max_angle) == (20.0, 90.0)
        s.update(0.4, 50.0, side="left")  # the other knee: range starts again
        assert (s.min_angle, s.max_angle) == (50.0, 50.0)
        assert [leg for *_, leg in s.history] == ["right"] * 4 + ["left"]

    def test_plot_line_breaks_at_a_leg_change(self):
        same, switched = PanelState(), PanelState()
        for i, a in enumerate([30.0, 30.0, 120.0, 120.0]):
            same.update(i / 10, a, side="right")
            switched.update(i / 10, a, side="right" if i < 2 else "left")
        plot = (slice(522, 653), slice(45, 346))  # plot area of the 360 x 720 panel

        def line_pixels(state):  # the plot line is green, the background dark grey
            return int((render_panel(state, 720)[plot][..., 1] > 200).sum())

        # The jump from 30 to 120 deg is drawn only when the leg stays the same.
        assert 0 < line_pixels(switched) < line_pixels(same)

    def test_direction_none_keeps_previous(self):
        s = PanelState()
        s.update(0.0, 30.0, direction=-1)
        s.update(0.1, 30.0, direction=None)
        assert s.direction == -1


class TestRenderPanel:
    @pytest.mark.parametrize("height", [720, 480, 1080])
    def test_size_and_type(self, height):
        img = render_panel(PanelState(), height)
        assert img.shape == (height, round(360 * height / 720), 3)
        assert img.dtype == np.uint8

    def test_empty_and_nan_states_do_not_crash(self):
        s = PanelState()
        render_panel(s, 720)
        s.update(0.0, NAN)
        render_panel(s, 720)

    def test_drawing_follows_the_angle(self):
        a, b = PanelState(), PanelState()
        a.update(0.0, 20.0)
        b.update(0.0, 110.0)
        assert np.any(render_panel(a, 720) != render_panel(b, 720))


class TestDisplaySmoother:
    def test_single_frame_spike_is_removed(self):
        from module3_mediapipe_simulation.src.live_pipeline import make_display_smoother

        smooth = make_display_smoother(3.0, 30.0, median_window=5)
        signal = [45.0] * 20 + [100.0] + [45.0] * 20  # one wrong landmark frame
        assert max(abs(smooth(v) - 45.0) for v in signal) < 1e-6

    def test_median_window_one_is_plain_low_pass(self):
        from module3_mediapipe_simulation.src.angle_calculator import OnlineButterworthFilter
        from module3_mediapipe_simulation.src.live_pipeline import make_display_smoother

        smooth = make_display_smoother(3.0, 30.0, median_window=1)
        reference = OnlineButterworthFilter(3.0, 30.0)
        for v in [10.0, 30.0, NAN, 50.0, 20.0]:
            got, want = smooth(v), reference.update(v)
            assert got == pytest.approx(want, nan_ok=True)


class TestLiveWindow:
    """live_pipeline._Display with OpenCV's window functions replaced by fakes."""

    @pytest.fixture
    def fake_window(self, monkeypatch):
        import cv2

        shown = {"keys": []}
        monkeypatch.setattr(cv2, "namedWindow", lambda *args: None)
        monkeypatch.setattr(cv2, "imshow", lambda name, img: shown.update(img=img))
        monkeypatch.setattr(cv2, "waitKey", lambda ms: shown["keys"].pop(0))
        monkeypatch.setattr(cv2, "pollKey", lambda: shown["keys"].pop(0), raising=False)
        return shown

    @staticmethod
    def _result():
        from module3_mediapipe_simulation.src.live_pipeline import FrameAnalysis

        pixels = {"hip": (300, 100), "knee": (300, 250), "ankle": (400, 350), "foot": (430, 350)}
        return FrameAnalysis(side="right", visibility=0.9, angle_deg=45.0, valid=True,
                             pixels=pixels)

    def test_panel_is_stacked_right_of_the_video_and_keys_work(self, fake_window):
        from module3_mediapipe_simulation.src.live_pipeline import _Display

        display = _Display(show_panel=True)
        frame = np.zeros((480, 640, 3), dtype=np.uint8)
        fake_window["keys"] = [ord("c"), ord("q")]

        assert display.show(frame, self._result(), 45.0, NAN, 30.0, 0.0, 0)  # 'c': go on
        assert fake_window["img"].shape == (480, 640 + 240, 3)
        assert display.panel.direction == 1
        assert math.isnan(display.panel.max_angle)  # cleared by 'c'
        assert not display.show(frame, None, NAN, NAN, 30.0, 0.1, 1)  # 'q': quit

    def test_panel_image_is_redrawn_every_third_frame(self, fake_window, monkeypatch):
        from module3_mediapipe_simulation.src import live_pipeline, side_panel

        renders = []
        real = side_panel.render_panel
        monkeypatch.setattr(side_panel, "render_panel",
                            lambda state, h: renders.append(state.frame_idx) or real(state, h))
        display = live_pipeline._Display(show_panel=True, panel_every=3)
        fake_window["keys"] = [-1] * 7
        for i in range(7):
            display.show(np.zeros((480, 640, 3), np.uint8), self._result(), 45.0 + i, NAN,
                         30.0, i / 30, i)
        assert renders == [0, 3, 6]
        assert display.panel.frame_idx == 6  # the state still saw every frame

    def test_no_panel_shows_the_video_only(self, fake_window):
        from module3_mediapipe_simulation.src.live_pipeline import _Display

        display = _Display(show_panel=False)
        fake_window["keys"] = [27]  # ESC
        assert not display.show(np.zeros((480, 640, 3), dtype=np.uint8), None,
                                NAN, NAN, 30.0, 0.0, 0)
        assert fake_window["img"].shape == (480, 640, 3)
