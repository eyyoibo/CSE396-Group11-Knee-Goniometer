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


def _write_csv(path, t, angle, valid=None, inference_ms=20.0, with_timing=True,
               sharpness=None):
    valid = np.ones(len(t), dtype=int) if valid is None else valid
    cols = ["timestamp_s", "frame", "side", "visibility", "angle_raw_deg",
            "angle_filtered_deg", "valid"]
    if with_timing:
        cols += ["capture_ms", "inference_ms", "display_ms", "fps",
                 "hip_visibility", "knee_visibility", "ankle_visibility",
                 "sharpness", "brightness"]
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(cols)
        for i, (ti, ai, vi) in enumerate(zip(t, angle, valid)):
            row = [f"{ti:.4f}", i, "left", "0.9", f"{ai:.3f}" if vi else "", "", int(vi)]
            if with_timing:
                sharp = "" if sharpness is None else f"{sharpness[i]:.2f}"
                row += ["5.0", f"{inference_ms:.2f}", "3.0", "30.0", "0.95", "0.90", "0.85",
                        sharp, "120.00" if sharpness is not None else ""]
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


class TestProcessedAndStalls:
    def test_all_frames_processed(self):
        assert acr.processed_ratio(np.arange(300) / 30.0, 30.0) == pytest.approx(1.0)

    def test_slow_loop_skips_frames_evenly(self):
        # 21 FPS loop on a 30 FPS camera: no single gap, but 30 % never processed.
        t = np.arange(21 * 60) / 21.0
        assert acr.processed_ratio(t, 30.0) == pytest.approx(0.7, abs=0.01)
        assert acr.stalls(t, 30.0)["missing"] == 0

    def test_unknown_driver_fps(self):
        assert math.isnan(acr.processed_ratio(np.arange(30) / 30.0, None))

    def test_stalls_from_median_period(self):
        t = np.delete(np.arange(100) / 30.0, [10, 11, 50])  # 3 frames missing
        r = acr.stalls(t)
        assert r["missing"] == 3
        assert r["period_ms"] == pytest.approx(1000 / 30.0)

    def test_nominal_fps_overrides_median(self):
        t = np.arange(31) / 15.0
        assert acr.stalls(t)["missing"] == 0
        assert acr.stalls(t, nominal_fps=30.0)["missing"] == 30


class TestKneeNoiseAndDrift:
    def test_constant_angle(self):
        t = np.arange(90) / 30.0
        a, v = np.full(90, 10.0), np.ones(90)
        assert acr.knee_noise(t, a, v) == 0
        assert acr.knee_drift(t, a, v) == 0

    def test_noise_ignores_slow_movement(self):
        # A slow squat (0 -> 140 deg in 6 s) with 1 deg noise: the noise
        # figure stays near 1 deg although the angle spans 140 deg.
        rng = np.random.default_rng(1)
        t = np.arange(12 * 21) / 21.0
        a = 70 - 70 * np.cos(2 * np.pi * t / 12.0) + rng.normal(0, 1.0, len(t))
        noise = acr.knee_noise(t, a, np.ones(len(t)))
        assert 0.8 < noise < 1.1
        assert acr.knee_spread(a, np.ones(len(t)))["std"] > 40

    def test_drift_is_range_of_second_means(self):
        t = np.arange(10 * 30) / 30.0
        a = np.repeat(np.arange(10.0), 30)  # 0, 1, ..., 9 deg, one level per second
        assert acr.knee_drift(t, a, np.ones(len(t))) == pytest.approx(9.0)
        assert acr.knee_noise(t, a, np.ones(len(t))) < 0.5

    def test_invalid_frames_are_skipped(self):
        t = np.arange(60) / 30.0
        a = np.full(60, 5.0)
        a[::7] = 90.0
        v = np.ones(60)
        v[::7] = 0
        assert acr.knee_noise(t, a, v) == 0
        assert acr.knee_spread(a, v)["std"] == 0

    def test_too_few_frames(self):
        assert math.isnan(acr.knee_noise(np.arange(2.0), np.zeros(2), np.ones(2)))
        assert math.isnan(acr.knee_drift(np.arange(3) / 30.0, np.zeros(3), np.ones(3)))


def test_end_to_end_report(tmp_path, capsys):
    rng = np.random.default_rng(0)
    t = np.arange(300) / 30.0
    angle = 5.0 + rng.normal(0, 0.5, len(t))
    valid = np.ones(len(t), dtype=int)
    valid[::10] = 0
    sharp = np.where(np.arange(300) < 150, 500.0, 300.0)  # focus jumps half-way
    path = tmp_path / "still_01.csv"
    _write_csv(path, t, angle, valid, inference_ms=25.0, sharpness=sharp)
    (tmp_path / "still_01.meta.json").write_text(json.dumps({
        "note": "lab, ceiling light",
        "source": {"kind": "camera", "camera_index": 0, "backend": "MSMF"},
        "actual": {"width": 1280, "height": 720, "driver_fps": 30.0},
        "model": "pose_landmarker_full.task",
    }))

    run = acr.load_run(str(path))
    assert acr.fill_quality_from_video(run, str(path)) == "csv"
    report = acr.analyze(run, "still_01", acr.load_metadata(str(path)), "csv")
    assert report.frames == 300
    assert report.fps_mean == pytest.approx(30.0, abs=0.01)  # CSV rounds t to 0.1 ms
    assert report.processed_ratio == pytest.approx(1.0, abs=0.01)
    assert report.inference.mean == pytest.approx(25.0)
    assert report.valid_ratio == pytest.approx(0.9)
    assert report.knee_noise_deg == pytest.approx(0.5, abs=0.1)
    assert report.sharpness.mean == pytest.approx(400.0)
    assert report.visibility_mean["ankle"] == pytest.approx(0.85)

    assert acr.main([str(path), "--markdown", "--from", "0"]) == 0
    out = capsys.readouterr().out
    assert "| still_01 | cam 0 / MSMF, 1280x720, full | 30.0 (30-30) | 100 | 25.0 /" in out
    assert "| 25 | 120-120 |" in out  # sharpness CV 100/400, constant brightness

    assert acr.main([str(path), "--from", "0"]) == 0
    report_text = capsys.readouterr().out
    assert "Note:       lab, ceiling light" in report_text
    assert "sharpness 400 (CV 25 %, min 300)" in report_text


def test_quality_from_recorded_video(tmp_path):
    cv2 = pytest.importorskip("cv2")
    path = tmp_path / "old.csv"
    _write_csv(path, np.arange(6) / 30.0, np.zeros(6))  # no sharpness values
    writer = cv2.VideoWriter(str(tmp_path / "old.avi"), cv2.VideoWriter_fourcc(*"MJPG"),
                             30.0, (64, 48))
    for i in range(6):
        writer.write(np.full((48, 64, 3), 40 * i, np.uint8))
    writer.release()

    run = acr.load_run(str(path))
    assert acr.fill_quality_from_video(run, str(path)) == "video"
    assert run["brightness"][0] < run["brightness"][-1]

    short = acr.load_run(str(path))
    short = {k: v[:4] for k, v in short.items()}  # 4 rows vs 6 video frames
    assert acr.fill_quality_from_video(short, str(path)) == ""


def test_time_window_and_old_csv(tmp_path):
    path = tmp_path / "old.csv"
    t = np.arange(300) / 30.0
    _write_csv(path, t, np.full(len(t), 20.0), with_timing=False)
    run = acr.load_run(str(path))
    assert acr.fill_quality_from_video(run, str(path)) == ""  # no video either
    run = acr.select_window(run, 2.0, 5.0)
    assert run["timestamp_s"].min() >= 2.0 and run["timestamp_s"].max() <= 5.0
    report = acr.analyze(run, "old")
    assert math.isnan(report.inference.mean)  # column missing in an older CSV
    assert report.knee_noise_deg == 0
    assert "no sharpness / brightness data" in acr.format_report(report)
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
    assert "| 30.0 (30-30) |" in capsys.readouterr().out
    assert acr.main([str(path), "--markdown", "--from", "0"]) == 0
    assert "(0-30)" in capsys.readouterr().out  # the loading gap is an empty second


def test_angle_choice_selects_the_column():
    t = np.arange(0, 10, 1 / 30)
    rng = np.random.default_rng(3)
    run = {name: np.full(len(t), np.nan) for name in acr.NUMERIC_COLUMNS}
    run.update(timestamp_s=t, valid=np.ones(len(t)),
               angle_raw_deg=5 + rng.normal(0, 1.0, len(t)),
               angle_filtered_deg=5 + rng.normal(0, 0.2, len(t)))
    raw = acr.analyze(run)
    filtered = acr.analyze(run, angle="filtered")
    assert raw.angle == "raw" and filtered.angle == "filtered"
    assert filtered.knee_noise_deg < 0.5 * raw.knee_noise_deg
    assert "Knee angle (filtered)" in acr.format_report(filtered)
