"""Tests for module2_interface_rmse.src.link_stats.LinkStats (no Qt needed)."""

import pytest

from module2_interface_rmse.src.link_stats import LinkStats


def feed(stats, seqs, t0=0.0, period=0.02):
    for i, seq in enumerate(seqs):
        stats.update(seq, seq * 20, t0 + i * period)


def test_clean_50hz_stream():
    s = LinkStats()
    feed(s, range(200))
    snap = s.snapshot(now=199 * 0.02)
    assert snap["rate_hz"] == pytest.approx(50.0, rel=0.01)
    assert snap["lost"] == 0 and snap["restarts"] == 0
    assert snap["device_dt_mean_ms"] == pytest.approx(20.0)
    assert snap["device_dt_max_ms"] == 20


def test_sequence_gaps_count_as_lost():
    s = LinkStats()
    feed(s, [0, 1, 2, 5, 6, 10])
    assert s.lost == 2 + 3
    assert s.received == 6
    assert s.loss_percent() == pytest.approx(100 * 5 / 11)


def test_device_restart_detected():
    s = LinkStats()
    feed(s, [100, 101, 102, 0, 1])
    assert s.restarts == 1
    assert s.lost == 0


def test_sequence_wraparound_is_not_a_restart():
    s = LinkStats()
    feed(s, [2**32 - 2, 2**32 - 1, 0, 1])
    assert s.restarts == 0 and s.lost == 0


def test_rate_drops_to_zero_after_silence():
    s = LinkStats(rate_window_s=2.0)
    feed(s, range(50))
    assert s.rate_hz(now=10.0) == 0.0
    assert s.seconds_since_last(10.0) == pytest.approx(10.0 - 49 * 0.02)


def test_reset():
    s = LinkStats()
    feed(s, [0, 5])
    s.reset()
    assert s.received == 0 and s.lost == 0 and s.last_seq is None
