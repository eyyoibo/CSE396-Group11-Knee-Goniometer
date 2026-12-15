"""Tests for scripts/analyze_camera_run.py (camera baseline figures, issue #74)."""

import csv
import importlib.util
import json
import math
from pathlib import Path

import numpy as np
import pytest

_spec = importlib.util.spec_from_file_location(
    "analyze_camera_run",
    Path(__file__).resolve().parents[2] / "scripts" / "analyze_camera_run.py",
)
acr = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(acr)


def _write_csv(path, t, angle, valid=None, inference_ms=20.0, with_timing=True):
    valid = np.ones(len(t), dtype=int) if valid is None else valid
    cols = ["timestamp_s", "frame", "side", "visibility", "angle_raw_deg",
            "angle_filtered_deg", "valid"]
    if with_timing:
        cols += ["capture_ms", "inference_ms", "display_ms", "fps",
                 "hip_visibility", "knee_visibility", "ankle_visibility"]
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(cols)
        for i, (ti, ai, vi) in enumerate(zip(t, angle, valid)):
            row = [f"{ti:.4f}", i, "left", "0.9", f"{ai:.3f}" if vi else "", "", int(vi)]
            if with_timing:
                row += ["5.0", f"{inference_ms:.2f}", "3.0", "30.0", "0.95", "0.90", "0.85"]
            w.writerow(row)


class TestFrameRate:
    def test_steady_30_fps(self):
        r = acr.frame_rate(np.arange(301) / 30.0)
        assert r["mean"] == pytest.approx(30.0)
        assert r["min"] == r["max"] == 30

    def test_slow_second_is_the_minimum(self):
        t = np.concatenate([np.arange(30) / 30.0, 1 + np.arange(15) / 15.0,
                            2 + np.arange(31) / 30.0])
        r = acr.frame_rate(t)
        assert r["min"] == 15 and r["max"] == 30

    def test_too_short(self):
        assert math.isnan(acr.frame_rate(np.array([0.0]))["mean"])
        assert math.isnan(acr.frame_rate(np.arange(10) / 30.0)["min"])


class TestDroppedFrames:
    def test_no_gaps(self):
        assert acr.dropped_frames(np.arange(100) / 30.0)["dropped"] == 0

    def test_counts_missing_frames_from_median_period(self):
        t = np.delete(np.arange(100) / 30.0, [10, 11, 50])  # 3 frames missing
        r = acr.dropped_frames(t)
        assert r["dropped"] == 3
        assert r["period_ms"] == pytest.approx(1000 / 30.0)

    def test_nominal_fps_overrides_median(self):
        # Camera delivers a steady 15 FPS while the driver claims 30: every
        # interval is one missing frame.
        t = np.arange(31) / 15.0
        assert acr.dropped_frames(t)["dropped"] == 0
        assert acr.dropped_frames(t, nominal_fps=30.0)["dropped"] == 30


class TestKneeJitter:
    def test_constant_angle_has_no_jitter(self):
        j = acr.knee_jitter(np.full(50, 10.0), np.ones(50))
        assert j["std"] == 0 and j["step_rms"] == 0 and j["range"] == 0

    def test_alternating_noise(self):
        a = np.array([10.0, 12.0] * 20)
        j = acr.knee_jitter(a, np.ones(len(a)))
        assert j["std"] == pytest.approx(1.0)
        assert j["step_rms"] == pytest.approx(2.0)
        assert j["range"] == pytest.approx(2.0)

    def test_steps_skip_invalid_frames(self):
        a = np.array([10.0, np.nan, 50.0, 50.0])
        v = np.array([1, 0, 1, 1])
        assert acr.knee_jitter(a, v)["step_rms"] == pytest.approx(0.0)

    def test_slow_drift_raises_std_not_step_rms(self):
        a = np.linspace(0, 10, 301)
        j = acr.knee_jitter(a, np.ones(len(a)))
        assert j["std"] > 2.5
        assert j["step_rms"] == pytest.approx(10 / 300)


def test_end_to_end_report(tmp_path, capsys):
    rng = np.random.default_rng(0)
    t = np.arange(300) / 30.0
    angle = 5.0 + rng.normal(0, 0.5, len(t))
    valid = np.ones(len(t), dtype=int)
    valid[::10] = 0
    path = tmp_path / "still_01.csv"
    _write_csv(path, t, angle, valid, inference_ms=25.0)
    (tmp_path / "still_01.meta.json").write_text(json.dumps({
        "note": "lab, ceiling light",
        "source": {"kind": "camera", "camera_index": 0, "backend": "MSMF"},
        "actual": {"width": 1280, "height": 720, "driver_fps": 30.0},
        "model": "pose_landmarker_full.task",
    }))

    run = acr.load_run(str(path))
    report = acr.analyze(run, "still_01", acr.load_metadata(str(path)))
    assert report.frames == 300
    assert report.fps_mean == pytest.approx(30.0, abs=0.01)  # CSV rounds t to 0.1 ms
    assert report.dropped_frames == 0
    assert report.inference.mean == pytest.approx(25.0)
    assert report.valid_ratio == pytest.approx(0.9)
    assert report.knee_std_deg == pytest.approx(0.5, abs=0.1)
    assert report.visibility_mean["ankle"] == pytest.approx(0.85)

    assert acr.main([str(path), "--markdown"]) == 0
    out = capsys.readouterr().out
    assert "| still_01 | cam 0 / MSMF, 1280x720, full | 30.0 (30-30) | 0 | 25.0 /" in out

    assert acr.main([str(path)]) == 0
    assert "Note:       lab, ceiling light" in capsys.readouterr().out


def test_time_window_and_old_csv(tmp_path):
    path = tmp_path / "old.csv"
    t = np.arange(300) / 30.0
    _write_csv(path, t, np.full(len(t), 20.0), with_timing=False)
    run = acr.select_window(acr.load_run(str(path)), 2.0, 5.0)
    assert run["timestamp_s"].min() >= 2.0 and run["timestamp_s"].max() <= 5.0
    report = acr.analyze(run, "old")
    assert math.isnan(report.inference.mean)  # column missing in an older CSV
    assert report.knee_std_deg == 0
    assert acr.markdown_row(report).startswith("| old | - |")


def test_empty_window_fails(tmp_path, capsys):
    path = tmp_path / "short.csv"
    _write_csv(path, np.arange(30) / 30.0, np.zeros(30))
    assert acr.main([str(path), "--from", "100"]) == 1


def test_default_skips_model_loading_frame(tmp_path, capsys):
    path = tmp_path / "warmup.csv"
    t = np.concatenate([[0.0], 2.0 + np.arange(90) / 30.0])  # 2 s model load first
    _write_csv(path, t, np.full(len(t), 5.0), inference_ms=20.0)
    assert acr.main([str(path), "--markdown"]) == 0
    assert "| 30.0 (30-30) | 0 |" in capsys.readouterr().out
    assert acr.main([str(path), "--markdown", "--from", "0"]) == 0
    assert "(0-30)" in capsys.readouterr().out  # the loading gap is an empty second
