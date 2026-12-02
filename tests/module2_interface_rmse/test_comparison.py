"""Tests for module2_interface_rmse.src.comparison (no Qt needed)."""

import math

import numpy as np
import pytest

from module2_interface_rmse.src.comparison import EncoderHistory, LiveComparison


def fill(hist, n=200, delay=lambda i: 0.010, angle=lambda t: 10 * t):
    for i in range(n):
        dev_ms = 1000 + i * 20
        t_dev = dev_ms / 1000.0
        hist.add(100.0 + t_dev + delay(i), dev_ms, angle(t_dev), -angle(t_dev))


class TestEncoderHistory:
    def test_jitter_removed_with_min_delay(self):
        h = EncoderHistory()
        rng = np.random.default_rng(0)
        delays = 0.010 + rng.uniform(0, 0.040, 200)
        fill(h, delay=lambda i: delays[i])
        # PC time of device time 2.0 s is 100 + 2.0 + min delay (~10 ms)
        t = 100.0 + 2.0 + delays.min()
        assert h.value_at(t, "left") == pytest.approx(20.0, abs=1e-6)
        assert h.value_at(t, "right") == pytest.approx(-20.0, abs=1e-6)

    def test_interpolates_between_packets(self):
        h = EncoderHistory()
        fill(h)
        assert h.value_at(100.0 + 2.01 + 0.010, "left") == pytest.approx(20.1)

    def test_outside_range_is_nan(self):
        h = EncoderHistory()
        fill(h, n=10)
        assert math.isnan(h.value_at(50.0, "left"))
        assert math.isnan(h.value_at(500.0, "left"))

    def test_gap_is_nan(self):
        h = EncoderHistory(max_gap_s=0.06)
        h.add(1.0, 1000, 0.0, 0.0)
        h.add(1.5, 1500, 5.0, 5.0)  # 500 ms gap (pause / loss)
        assert math.isnan(h.value_at(1.25, "left"))

    def test_restart_clears_history(self):
        h = EncoderHistory()
        fill(h, n=20)
        h.add(200.0, 5, 1.0, 1.0)  # device timestamp jumped back
        assert math.isnan(h.value_at(100.5, "left"))


class TestLiveComparison:
    def test_metrics(self):
        c = LiveComparison(window_s=5.0)
        for i, (e, cam) in enumerate([(10, 12), (20, 18), (30, 33), (40, float("nan"))]):
            c.add(i * 0.1, "left", e, cam)
        w = c.window_stats()
        assert w["n"] == 3
        assert w["valid_fraction"] == pytest.approx(0.75)
        assert w["mae"] == pytest.approx((2 + 2 + 3) / 3)
        assert w["rmse"] == pytest.approx(math.sqrt((4 + 4 + 9) / 3))
        assert w["bias"] == pytest.approx((2 - 2 + 3) / 3)

    def test_window_slides(self):
        c = LiveComparison(window_s=1.0)
        c.add(0.0, "left", 0.0, 10.0)
        c.add(2.0, "left", 0.0, 1.0)
        assert c.window_stats()["mae"] == pytest.approx(1.0)
        assert c.session_stats()["n"] == 2

    def test_session_bland_altman(self):
        c = LiveComparison()
        rng = np.random.default_rng(1)
        enc = rng.uniform(0, 90, 500)
        cam = enc + 2.0 + rng.normal(0, 1.0, 500)
        for i in range(500):
            c.add(i * 0.03, "right", enc[i], cam[i])
        s = c.session_stats()
        assert s["bias"] == pytest.approx(2.0, abs=0.2)
        assert s["upper_loa"] - s["lower_loa"] == pytest.approx(2 * 1.96 * 1.0, rel=0.15)

    def test_empty(self):
        c = LiveComparison()
        assert c.window_stats()["n"] == 0
        assert math.isnan(c.session_stats()["bias"])


class TestCameraPairer:
    def test_waits_for_encoder_then_pairs(self):
        from module2_interface_rmse.src.comparison import CameraPairer
        h, c = EncoderHistory(), LiveComparison()
        p = CameraPairer(h, c, max_wait_s=0.5)
        h.add(10.000, 1000, 10.0, 0.0)
        h.add(10.020, 1020, 12.0, 0.0)
        p.push(10.030, "left", 14.5)          # newer than the last packet
        assert p.process(now=10.031) == []    # not covered yet -> waits
        h.add(10.040, 1040, 14.0, 0.0)
        (t, d), = p.process(now=10.041)
        assert t == pytest.approx(10.030) and d == pytest.approx(1.5)
        assert c.window_stats()["n"] == 1

    def test_gives_up_after_max_wait(self):
        from module2_interface_rmse.src.comparison import CameraPairer
        h, c = EncoderHistory(), LiveComparison()
        p = CameraPairer(h, c, max_wait_s=0.2)
        p.push(5.0, "right", 30.0)
        (t, d), = p.process(now=5.3)
        assert math.isnan(d)
        assert c.window_stats()["valid_fraction"] == 0.0

    def test_ignores_unknown_side(self):
        from module2_interface_rmse.src.comparison import CameraPairer
        p = CameraPairer(EncoderHistory(), LiveComparison())
        p.push(1.0, "", 10.0)
        assert p.process(now=9.0) == []


class TestSessionPeakDiscrepancy:
    """LiveComparison surfaces the error at maximum flexion (issue_08)."""

    def test_peak_is_reported_from_the_session_pairs(self):
        cmp_ = LiveComparison(window_s=5.0)
        # A squat: the deepest flexion is 90 deg, where the camera is 5 low.
        for t, (enc, cam) in enumerate([(10.0, 11.0), (45.0, 46.0),
                                        (90.0, 85.0), (30.0, 31.0)]):
            cmp_.add(t * 0.02, "left", enc, cam)

        stats = cmp_.session_stats()

        assert stats["peak_flexion"] == pytest.approx(90.0)
        assert stats["peak_discrepancy"] == pytest.approx(-5.0)
        assert stats["peak_abs_discrepancy"] == pytest.approx(5.0)

    def test_unpaired_samples_do_not_create_a_peak(self):
        cmp_ = LiveComparison(window_s=5.0)
        cmp_.add(0.0, "left", float("nan"), 50.0)
        cmp_.add(0.02, "left", 40.0, float("nan"))

        stats = cmp_.session_stats()

        assert stats["n"] == 0
        assert math.isnan(stats["peak_flexion"])

    def test_reset_clears_the_peak(self):
        cmp_ = LiveComparison(window_s=5.0)
        cmp_.add(0.0, "left", 90.0, 80.0)
        cmp_.reset()

        assert math.isnan(cmp_.session_stats()["peak_flexion"])
