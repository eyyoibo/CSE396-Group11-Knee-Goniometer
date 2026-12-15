"""
Camera run analysis for Module 3: frame rate, loop timing and landmark jitter.

Reads the per-frame CSV that ``live_pipeline.py --csv`` writes (and the
``<name>.meta.json`` run info next to it, if present) and reports the numbers
used as the camera baseline (issue #74) and to check every later fix:

* FPS: mean over the whole run, and the slowest / fastest whole second.
* Dropped frames: gaps between frames longer than 1.5 frame periods; each
  gap counts ``round(gap / period) - 1`` missing frames. The period is
  1 / driver FPS from the run info, else the median frame interval.
* Capture, pose inference and display time per frame (mean, 95th
  percentile, max), from the CSV timing columns.
* Jitter of the raw knee angle while the subject stands still: the standard
  deviation, and the RMS of the frame-to-frame change
  ``sqrt(mean((a[i] - a[i-1])^2))`` over consecutive valid frames. The
  second one ignores slow drift and is the closest number to "the angle
  shakes on screen". Only meaningful for a standing-still run.
* Landmark visibility of hip, knee and ankle, and the share of valid frames.

Usage:
    python scripts/analyze_camera_run.py still_01.csv
    python scripts/analyze_camera_run.py still_01.csv --from 3 --to 28
    python scripts/analyze_camera_run.py still_01.csv squat_01.csv --markdown

``--from`` / ``--to`` (seconds) cut the start and end of the run, e.g. the
time spent walking to and from the marked spot. ``--from`` defaults to 1 s:
the first frame includes loading the pose model (about 2 s), which would
otherwise dominate the inference time and the slowest second. ``--from 0``
keeps it. ``--markdown`` prints one
README table row per run.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import csv
import json
import math
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence

import numpy as np

NUMERIC_COLUMNS = (
    "timestamp_s",
    "angle_raw_deg",
    "valid",
    "capture_ms",
    "inference_ms",
    "display_ms",
    "fps",
    "hip_visibility",
    "knee_visibility",
    "ankle_visibility",
)
GAP_FACTOR = 1.5  # a frame interval longer than this many periods is a gap
DEFAULT_START_S = 1.0  # skips the model loading in the first frame


@dataclass
class TimingStats:
    """Mean, 95th percentile and maximum of one timing column (ms)."""

    mean: float = math.nan
    p95: float = math.nan
    max: float = math.nan


@dataclass
class RunReport:
    """All figures of one run; NaN where the CSV has no data for it."""

    name: str
    frames: int
    duration_s: float
    fps_mean: float
    fps_min: float
    fps_max: float
    frame_period_ms: float
    dropped_frames: int
    capture: TimingStats
    inference: TimingStats
    display: TimingStats
    valid_ratio: float
    knee_std_deg: float
    knee_step_rms_deg: float
    knee_range_deg: float
    visibility_mean: Dict[str, float] = field(default_factory=dict)
    visibility_min: Dict[str, float] = field(default_factory=dict)
    meta: Dict[str, Any] = field(default_factory=dict)


def _to_float(text: Optional[str]) -> float:
    try:
        return float(text) if text not in (None, "") else math.nan
    except ValueError:
        return math.nan


def load_run(path: str) -> Dict[str, np.ndarray]:
    """
    Reads a live_pipeline CSV into float arrays, one per NUMERIC_COLUMNS name.
    Empty cells and columns an older CSV does not have become NaN.
    """
    columns: Dict[str, List[float]] = {name: [] for name in NUMERIC_COLUMNS}
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            for name in NUMERIC_COLUMNS:
                columns[name].append(_to_float(row.get(name)))
    return {name: np.asarray(values, dtype=float) for name, values in columns.items()}


def load_metadata(csv_path: str) -> Dict[str, Any]:
    """The ``<name>.meta.json`` written next to the CSV, or {} if there is none."""
    p = Path(csv_path)
    meta = p.with_name(p.stem + ".meta.json")
    if not meta.is_file():
        return {}
    try:
        return json.loads(meta.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}


def select_window(run: Dict[str, np.ndarray], start_s: Optional[float],
                  end_s: Optional[float]) -> Dict[str, np.ndarray]:
    """Keeps the rows with ``start_s <= timestamp_s <= end_s`` (None = open end)."""
    t = run["timestamp_s"]
    mask = np.ones(len(t), dtype=bool)
    if start_s is not None:
        mask &= t >= start_s
    if end_s is not None:
        mask &= t <= end_s
    return {name: values[mask] for name, values in run.items()}


def frame_rate(t: np.ndarray) -> Dict[str, float]:
    """
    Mean FPS ``(N - 1) / (t_last - t_first)`` and the frame count of the
    slowest and fastest whole one-second bin (the last, partial bin is
    skipped). min/max are NaN for runs shorter than one second.
    """
    t = t[np.isfinite(t)]
    if len(t) < 2 or t[-1] <= t[0]:
        return {"mean": math.nan, "min": math.nan, "max": math.nan}
    mean = (len(t) - 1) / (t[-1] - t[0])
    rel = t - t[0]
    full_seconds = int(math.floor(rel[-1]))
    if full_seconds < 1:
        return {"mean": mean, "min": math.nan, "max": math.nan}
    counts = np.bincount(rel.astype(int), minlength=full_seconds + 1)[:full_seconds]
    return {"mean": mean, "min": float(counts.min()), "max": float(counts.max())}


def dropped_frames(t: np.ndarray, nominal_fps: Optional[float] = None) -> Dict[str, float]:
    """
    Counts frames missing from gaps in the timestamps.

    Args:
        t: Frame timestamps in seconds.
        nominal_fps: Expected rate (camera driver FPS). If None or <= 0, the
            median frame interval is used as the expected period.

    Returns:
        ``{"period_ms": expected period, "dropped": missing frame count}``.
    """
    t = t[np.isfinite(t)]
    if len(t) < 3:
        return {"period_ms": math.nan, "dropped": 0}
    dt = np.diff(t)
    dt = dt[dt > 0]
    if len(dt) == 0:
        return {"period_ms": math.nan, "dropped": 0}
    period = 1.0 / nominal_fps if nominal_fps and nominal_fps > 0 else float(np.median(dt))
    gaps = dt[dt > GAP_FACTOR * period]
    dropped = int(np.sum(np.round(gaps / period) - 1)) if len(gaps) else 0
    return {"period_ms": period * 1000.0, "dropped": max(0, dropped)}


def timing_stats(values: np.ndarray) -> TimingStats:
    """Mean, 95th percentile and max of the finite values (NaN if none)."""
    v = values[np.isfinite(values)]
    if len(v) == 0:
        return TimingStats()
    return TimingStats(float(v.mean()), float(np.percentile(v, 95)), float(v.max()))


def knee_jitter(angle: np.ndarray, valid: np.ndarray) -> Dict[str, float]:
    """
    Noise of the raw knee angle over the valid frames.

    Returns:
        ``std`` (deg), ``step_rms`` = RMS of the change between consecutive
        frames that are both valid (deg), and ``range`` = max - min (deg).
    """
    ok = (valid == 1) & np.isfinite(angle)
    a = angle[ok]
    if len(a) < 2:
        return {"std": math.nan, "step_rms": math.nan, "range": math.nan}
    both = ok[1:] & ok[:-1]
    steps = np.diff(angle)[both]
    step_rms = float(np.sqrt(np.mean(steps ** 2))) if len(steps) else math.nan
    return {"std": float(a.std()), "step_rms": step_rms, "range": float(a.max() - a.min())}


def analyze(run: Dict[str, np.ndarray], name: str = "",
            meta: Optional[Dict[str, Any]] = None) -> RunReport:
    """Computes every figure of one (already windowed) run."""
    meta = meta or {}
    t = run["timestamp_s"]
    rate = frame_rate(t)
    driver_fps = meta.get("actual", {}).get("driver_fps")
    gaps = dropped_frames(t, driver_fps)
    jitter = knee_jitter(run["angle_raw_deg"], run["valid"])
    finite_t = t[np.isfinite(t)]
    vis_mean, vis_min = {}, {}
    for joint in ("hip", "knee", "ankle"):
        v = run[f"{joint}_visibility"]
        v = v[np.isfinite(v)]
        vis_mean[joint] = float(v.mean()) if len(v) else math.nan
        vis_min[joint] = float(v.min()) if len(v) else math.nan
    return RunReport(
        name=name,
        frames=len(t),
        duration_s=float(finite_t[-1] - finite_t[0]) if len(finite_t) > 1 else 0.0,
        fps_mean=rate["mean"],
        fps_min=rate["min"],
        fps_max=rate["max"],
        frame_period_ms=gaps["period_ms"],
        dropped_frames=int(gaps["dropped"]),
        capture=timing_stats(run["capture_ms"]),
        inference=timing_stats(run["inference_ms"]),
        display=timing_stats(run["display_ms"]),
        valid_ratio=float(np.mean(run["valid"] == 1)) if len(t) else math.nan,
        knee_std_deg=jitter["std"],
        knee_step_rms_deg=jitter["step_rms"],
        knee_range_deg=jitter["range"],
        visibility_mean=vis_mean,
        visibility_min=vis_min,
        meta=meta,
    )


def _f(value: float, fmt: str = ".1f") -> str:
    return format(value, fmt) if math.isfinite(value) else "-"


def _setup_text(meta: Dict[str, Any]) -> str:
    """'cam 0 / MSMF, 1280x720, full' from the run info, or '' if unknown."""
    if not meta:
        return ""
    src = meta.get("source", {})
    actual = meta.get("actual", {})
    where = f"cam {src['camera_index']}" if src.get("kind") == "camera" else "video"
    if src.get("backend"):
        where += f" / {src['backend']}"
    model = str(meta.get("model", "")).replace("pose_landmarker_", "").replace(".task", "")
    size = f"{actual.get('width', '?')}x{actual.get('height', '?')}"
    return ", ".join(part for part in (where, size, model) if part)


def format_report(r: RunReport) -> str:
    """Human-readable multi-line report of one run."""
    lines = [f"== {r.name} =="]
    setup = _setup_text(r.meta)
    if setup:
        lines.append(f"Setup:      {setup}")
    if r.meta.get("note"):
        lines.append(f"Note:       {r.meta['note']}")
    lines += [
        f"Frames:     {r.frames} in {r.duration_s:.1f} s",
        f"FPS:        mean {_f(r.fps_mean)}  (slowest second {_f(r.fps_min, '.0f')}, "
        f"fastest {_f(r.fps_max, '.0f')})",
        f"Dropped:    {r.dropped_frames} frames "
        f"(expected period {_f(r.frame_period_ms)} ms)",
    ]
    for label, s in (("Capture", r.capture), ("Inference", r.inference),
                     ("Display", r.display)):
        lines.append(f"{label + ':':<11} mean {_f(s.mean)} ms  p95 {_f(s.p95)} ms  "
                     f"max {_f(s.max)} ms")
    lines += [
        f"Valid:      {_f(r.valid_ratio * 100, '.0f')} % of frames",
        f"Knee angle: std {_f(r.knee_std_deg, '.2f')} deg  frame-to-frame RMS "
        f"{_f(r.knee_step_rms_deg, '.2f')} deg  range {_f(r.knee_range_deg)} deg",
        "Visibility: " + "  ".join(
            f"{j} {_f(r.visibility_mean.get(j, math.nan), '.2f')} "
            f"(min {_f(r.visibility_min.get(j, math.nan), '.2f')})"
            for j in ("hip", "knee", "ankle")),
    ]
    return "\n".join(lines)


MARKDOWN_HEADER = (
    "| Run | Setup | FPS mean (min-max) | Dropped | Inference ms mean / p95 "
    "| Capture ms mean | Valid % | Knee std (deg) | Frame-to-frame RMS (deg) |\n"
    "|---|---|---|---|---|---|---|---|---|"
)


def markdown_row(r: RunReport) -> str:
    """One README table row matching MARKDOWN_HEADER."""
    return (
        f"| {r.name} | {_setup_text(r.meta) or '-'} "
        f"| {_f(r.fps_mean)} ({_f(r.fps_min, '.0f')}-{_f(r.fps_max, '.0f')}) "
        f"| {r.dropped_frames} "
        f"| {_f(r.inference.mean)} / {_f(r.inference.p95)} "
        f"| {_f(r.capture.mean)} "
        f"| {_f(r.valid_ratio * 100, '.0f')} "
        f"| {_f(r.knee_std_deg, '.2f')} "
        f"| {_f(r.knee_step_rms_deg, '.2f')} |"
    )


def main(argv: Optional[Sequence[str]] = None) -> int:
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("csv", nargs="+", help="CSV file(s) written by live_pipeline.py --csv")
    p.add_argument("--from", dest="start", type=float, default=DEFAULT_START_S,
                   help=f"ignore frames before this time in s (default {DEFAULT_START_S}: "
                        "model loading)")
    p.add_argument("--to", dest="end", type=float, default=None,
                   help="ignore frames after this time (s)")
    p.add_argument("--markdown", action="store_true",
                   help="print a README table (one row per run) instead of the report")
    args = p.parse_args(argv)

    reports = []
    for path in args.csv:
        run = select_window(load_run(path), args.start, args.end)
        if len(run["timestamp_s"]) == 0:
            print(f"{path}: no frames in the selected time window.", file=sys.stderr)
            return 1
        reports.append(analyze(run, Path(path).stem, load_metadata(path)))

    if args.markdown:
        print(MARKDOWN_HEADER)
        for r in reports:
            print(markdown_row(r))
    else:
        print("\n\n".join(format_report(r) for r in reports))
    return 0


if __name__ == "__main__":
    sys.exit(main())
