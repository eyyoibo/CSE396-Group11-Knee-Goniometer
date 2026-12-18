"""
Camera run analysis for Module 3: frame rate, loop timing, angle noise and
image quality.

Reads the per-frame CSV that ``live_pipeline.py --csv`` writes (and the
``<name>.meta.json`` run info next to it, if present) and reports the numbers
used as the camera baseline (issue #74) and to check every later fix:

* FPS: mean over the run, and the slowest / fastest whole second.
* Processed frames: how many of the frames the camera delivered the loop
  actually processed, ``N / (span * driver_fps + 1)``. A loop slower than
  the camera skips frames evenly (e.g. 21 of 30 per second), which no
  single gap shows.
* Stalls: gaps between frames longer than 1.5 frame periods; each counts
  ``round(gap / period) - 1`` missing frames.
* Capture, pose inference and display time per frame (mean, 95th
  percentile, max), from the CSV timing columns.
* Knee angle noise, split in two:
  - noise: RMS of ``a[i] - mean(a over t[i] +/- 0.25 s)`` over the valid
    frames. The short centred window follows slow movement (a slow squat,
    a shift of weight), so what is left is the frame-to-frame jitter. Valid
    for still and moving runs.
  - drift: max - min of the one-second means of the angle (seconds with at
    least 5 valid frames). Only meaningful while standing still, where it
    shows the angle wandering although the leg does not move.
  The plain standard deviation and the RMS of the change between
  consecutive frames are reported as well.
* Image quality: sharpness (variance of the Laplacian) and brightness of
  the raw frames, from the CSV columns; for an older CSV without them, from
  the ``--record`` video with the same name next to the CSV (compressed, so
  only roughly comparable). A changing sharpness on a still scene means
  focus hunting, a changing brightness means auto-exposure.
* Landmark visibility of hip, knee and ankle, and the share of valid frames.

Usage:
    python scripts/analyze_camera_run.py recordings/camera_baseline/still_cam1.csv
    python scripts/analyze_camera_run.py still_cam1.csv --from 5 --to 58
    python scripts/analyze_camera_run.py still_cam1.csv squat_cam1.csv --markdown

``--from`` / ``--to`` (seconds) cut the start and end of the run: loading
the pose model (2 - 4 s) and walking to and from the marked spot.
``--from`` defaults to 1 s, which removes the model loading only; check the
per-second visibility of a run and cut the settling time as well.
``--markdown`` prints one README table row per run.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import csv
import json
import math
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np

NUMERIC_COLUMNS = (
    "timestamp_s",
    "angle_raw_deg",
    "angle_smoothed_deg",
    "angle_filtered_deg",
    "valid",
    "capture_ms",
    "inference_ms",
    "display_ms",
    "fps",
    "hip_visibility",
    "knee_visibility",
    "ankle_visibility",
    "sharpness",
    "brightness",
)
# --angle choices -> CSV column. raw: unfiltered landmarks (what the encoder
# comparison uses); smoothed: after the landmark filter (issue #77);
# filtered: the displayed angle, after the display filter as well.
ANGLE_COLUMNS = {"raw": "angle_raw_deg", "smoothed": "angle_smoothed_deg",
                 "filtered": "angle_filtered_deg"}
GAP_FACTOR = 1.5  # a frame interval longer than this many periods is a gap
DEFAULT_START_S = 1.0  # skips the model loading in the first frame
NOISE_HALF_WINDOW_S = 0.25  # centred window of the noise reference mean
DRIFT_MIN_FRAMES = 5  # valid frames a second needs to count for the drift
VIDEO_SUFFIXES = (".mp4", ".avi", ".mkv")


@dataclass
class Stats:
    """Mean, 95th percentile, minimum and maximum of one column."""

    mean: float = math.nan
    p95: float = math.nan
    min: float = math.nan
    max: float = math.nan
    std: float = math.nan


@dataclass
class RunReport:
    """All figures of one run; NaN where the CSV has no data for it."""

    name: str
    frames: int
    duration_s: float
    fps_mean: float
    fps_min: float
    fps_max: float
    processed_ratio: float
    stall_frames: int
    frame_period_ms: float
    capture: Stats
    inference: Stats
    display: Stats
    valid_ratio: float
    knee_noise_deg: float
    knee_drift_deg: float
    knee_std_deg: float
    knee_step_rms_deg: float
    sharpness: Stats
    brightness: Stats
    quality_source: str = ""  # "csv", "video" or "" (none)
    visibility_mean: Dict[str, float] = field(default_factory=dict)
    visibility_min: Dict[str, float] = field(default_factory=dict)
    meta: Dict[str, Any] = field(default_factory=dict)
    angle: str = "raw"  # ANGLE_COLUMNS key the knee figures were computed from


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


def find_video(csv_path: str) -> Optional[Path]:
    """The recorded video with the CSV's name (``run.csv`` -> ``run.mp4``), if any."""
    p = Path(csv_path)
    for suffix in VIDEO_SUFFIXES:
        video = p.with_suffix(suffix)
        if video.is_file():
            return video
    return None


def video_quality(video_path: Path) -> Tuple[np.ndarray, np.ndarray]:
    """
    Sharpness and brightness of every frame of a recorded video, with the
    same measure as the live pipeline (camera_capture.frame_quality).
    """
    import cv2

    sharp, bright = [], []
    cap = cv2.VideoCapture(str(video_path))
    try:
        while True:
            ok, frame = cap.read()
            if not ok:
                break
            grey = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
            while grey.shape[1] > 640:
                grey = cv2.pyrDown(grey)
            _, std = cv2.meanStdDev(cv2.Laplacian(grey, cv2.CV_16S))
            sharp.append(float(std[0, 0]) ** 2)
            bright.append(cv2.mean(grey)[0])
    finally:
        cap.release()
    return np.asarray(sharp, dtype=float), np.asarray(bright, dtype=float)


def fill_quality_from_video(run: Dict[str, np.ndarray], csv_path: str) -> str:
    """
    Fills the sharpness / brightness columns of an older CSV from its video.
    The recorder writes one video frame per CSV row, so frame i is row i.

    Returns:
        "csv" if the CSV already had the columns, "video" if they were filled
        from the video, "" if neither is available or the counts differ.
    """
    if np.isfinite(run["sharpness"]).any():
        return "csv"
    video = find_video(csv_path)
    if video is None:
        return ""
    sharp, bright = video_quality(video)
    if len(sharp) != len(run["timestamp_s"]):
        return ""
    run["sharpness"], run["brightness"] = sharp, bright
    return "video"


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


def processed_ratio(t: np.ndarray, nominal_fps: Optional[float]) -> float:
    """
    Share of the camera's frames that were processed:
    ``N / (span * nominal_fps + 1)``, capped at 1. NaN without a nominal FPS.
    """
    t = t[np.isfinite(t)]
    if not nominal_fps or nominal_fps <= 0 or len(t) < 2 or t[-1] <= t[0]:
        return math.nan
    expected = (t[-1] - t[0]) * nominal_fps + 1
    return min(1.0, len(t) / expected)


def stalls(t: np.ndarray, nominal_fps: Optional[float] = None) -> Dict[str, float]:
    """
    Counts frames missing from gaps in the timestamps.

    Args:
        t: Frame timestamps in seconds.
        nominal_fps: Expected rate (camera driver FPS). If None or <= 0, the
            median frame interval is used as the expected period.

    Returns:
        ``{"period_ms": expected period, "missing": missing frame count}``.
    """
    t = t[np.isfinite(t)]
    if len(t) < 3:
        return {"period_ms": math.nan, "missing": 0}
    dt = np.diff(t)
    dt = dt[dt > 0]
    if len(dt) == 0:
        return {"period_ms": math.nan, "missing": 0}
    period = 1.0 / nominal_fps if nominal_fps and nominal_fps > 0 else float(np.median(dt))
    gaps = dt[dt > GAP_FACTOR * period]
    missing = int(np.sum(np.round(gaps / period) - 1)) if len(gaps) else 0
    return {"period_ms": period * 1000.0, "missing": max(0, missing)}


def column_stats(values: np.ndarray) -> Stats:
    """Mean, p95, min, max and std of the finite values (NaN if none)."""
    v = values[np.isfinite(values)]
    if len(v) == 0:
        return Stats()
    return Stats(float(v.mean()), float(np.percentile(v, 95)), float(v.min()),
                 float(v.max()), float(v.std()))


def knee_noise(t: np.ndarray, angle: np.ndarray, valid: np.ndarray,
               half_window_s: float = NOISE_HALF_WINDOW_S) -> float:
    """
    RMS of the raw angle around its centred moving mean
    ``mean(a[j] for |t[j] - t[i]| <= half_window_s)``, over valid frames whose
    window holds at least 3 valid frames. NaN if there are none.

    The moving mean follows any movement slower than the window, so the
    result is the frame-to-frame jitter both while standing still and during
    a slow squat. With n frames in the window the residual is
    ``sqrt(1 - 1/n)`` of the true noise (5 % low for n = 11).
    """
    ok = (valid == 1) & np.isfinite(angle) & np.isfinite(t)
    tv, av = t[ok], angle[ok]
    if len(av) < 3:
        return math.nan
    lo = np.searchsorted(tv, tv - half_window_s, side="left")
    hi = np.searchsorted(tv, tv + half_window_s, side="right")
    csum = np.concatenate([[0.0], np.cumsum(av)])
    n = hi - lo
    use = n >= 3
    if not use.any():
        return math.nan
    local_mean = (csum[hi] - csum[lo])[use] / n[use]
    return float(np.sqrt(np.mean((av[use] - local_mean) ** 2)))


def knee_drift(t: np.ndarray, angle: np.ndarray, valid: np.ndarray,
               min_frames: int = DRIFT_MIN_FRAMES) -> float:
    """
    Max - min of the one-second means of the valid angle (seconds counted
    from the first frame, with at least ``min_frames`` valid frames).
    NaN with fewer than two such seconds.
    """
    ok = (valid == 1) & np.isfinite(angle) & np.isfinite(t)
    if ok.sum() < 2:
        return math.nan
    tv, av = t[ok], angle[ok]
    bins = (tv - tv[0]).astype(int)
    means = [av[bins == b].mean() for b in np.unique(bins)
             if (bins == b).sum() >= min_frames]
    if len(means) < 2:
        return math.nan
    return float(max(means) - min(means))


def knee_spread(angle: np.ndarray, valid: np.ndarray) -> Dict[str, float]:
    """Standard deviation and RMS of the consecutive-frame change (deg)."""
    ok = (valid == 1) & np.isfinite(angle)
    a = angle[ok]
    if len(a) < 2:
        return {"std": math.nan, "step_rms": math.nan}
    both = ok[1:] & ok[:-1]
    steps = np.diff(angle)[both]
    step_rms = float(np.sqrt(np.mean(steps ** 2))) if len(steps) else math.nan
    return {"std": float(a.std()), "step_rms": step_rms}


def analyze(run: Dict[str, np.ndarray], name: str = "",
            meta: Optional[Dict[str, Any]] = None, quality_source: str = "",
            angle: str = "raw") -> RunReport:
    """
    Computes every figure of one (already windowed) run; the knee figures
    use the ANGLE_COLUMNS column named by ``angle``.
    """
    meta = meta or {}
    t = run["timestamp_s"]
    angle_name = angle
    angle, valid = run[ANGLE_COLUMNS[angle_name]], run["valid"]
    rate = frame_rate(t)
    driver_fps = meta.get("actual", {}).get("driver_fps")
    gaps = stalls(t, driver_fps)
    spread = knee_spread(angle, valid)
    finite_t = t[np.isfinite(t)]
    vis_mean, vis_min = {}, {}
    for joint in ("hip", "knee", "ankle"):
        s = column_stats(run[f"{joint}_visibility"])
        vis_mean[joint], vis_min[joint] = s.mean, s.min
    sharp = column_stats(run["sharpness"])
    return RunReport(
        name=name,
        frames=len(t),
        duration_s=float(finite_t[-1] - finite_t[0]) if len(finite_t) > 1 else 0.0,
        fps_mean=rate["mean"],
        fps_min=rate["min"],
        fps_max=rate["max"],
        processed_ratio=processed_ratio(t, driver_fps),
        stall_frames=int(gaps["missing"]),
        frame_period_ms=gaps["period_ms"],
        capture=column_stats(run["capture_ms"]),
        inference=column_stats(run["inference_ms"]),
        display=column_stats(run["display_ms"]),
        valid_ratio=float(np.mean(valid == 1)) if len(t) else math.nan,
        knee_noise_deg=knee_noise(t, angle, valid),
        knee_drift_deg=knee_drift(t, angle, valid),
        knee_std_deg=spread["std"],
        knee_step_rms_deg=spread["step_rms"],
        sharpness=sharp,
        brightness=column_stats(run["brightness"]),
        quality_source=quality_source if math.isfinite(sharp.mean) else "",
        visibility_mean=vis_mean,
        visibility_min=vis_min,
        meta=meta,
        angle=angle_name,
    )


def _f(value: float, fmt: str = ".1f") -> str:
    return format(value, fmt) if math.isfinite(value) else "-"


def _cv_percent(s: Stats) -> float:
    """Coefficient of variation std / mean in percent."""
    return 100.0 * s.std / s.mean if math.isfinite(s.mean) and s.mean > 0 else math.nan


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
        f"Processed:  {_f(r.processed_ratio * 100, '.0f')} % of the camera's frames",
        f"Stalls:     {r.stall_frames} frames lost in gaps > {GAP_FACTOR} x "
        f"{_f(r.frame_period_ms)} ms",
    ]
    for label, s in (("Capture", r.capture), ("Inference", r.inference),
                     ("Display", r.display)):
        lines.append(f"{label + ':':<11} mean {_f(s.mean)} ms  p95 {_f(s.p95)} ms  "
                     f"max {_f(s.max)} ms")
    lines += [
        f"Valid:      {_f(r.valid_ratio * 100, '.0f')} % of frames",
        f"Knee angle ({r.angle}): noise {_f(r.knee_noise_deg, '.2f')} deg  drift "
        f"{_f(r.knee_drift_deg, '.1f')} deg (still runs only)  std "
        f"{_f(r.knee_std_deg, '.2f')} deg  frame-to-frame RMS "
        f"{_f(r.knee_step_rms_deg, '.2f')} deg",
    ]
    if r.quality_source:
        src = " (from the compressed video)" if r.quality_source == "video" else ""
        lines.append(
            f"Image:      sharpness {_f(r.sharpness.mean, '.0f')} (CV "
            f"{_f(_cv_percent(r.sharpness), '.0f')} %, min {_f(r.sharpness.min, '.0f')})  "
            f"brightness {_f(r.brightness.min, '.0f')}-{_f(r.brightness.max, '.0f')}{src}")
    else:
        lines.append("Image:      no sharpness / brightness data")
    lines.append("Visibility: " + "  ".join(
        f"{j} {_f(r.visibility_mean.get(j, math.nan), '.2f')} "
        f"(min {_f(r.visibility_min.get(j, math.nan), '.2f')})"
        for j in ("hip", "knee", "ankle")))
    return "\n".join(lines)


MARKDOWN_HEADER = (
    "| Run | Setup | FPS mean (min-max) | Processed % | Inference ms mean / p95 "
    "| Display ms mean | Valid % | Knee noise (deg) | Knee drift (deg) "
    "| Sharpness CV % | Brightness range |\n"
    "|---|---|---|---|---|---|---|---|---|---|---|"
)


def markdown_row(r: RunReport) -> str:
    """One README table row matching MARKDOWN_HEADER."""
    return (
        f"| {r.name} | {_setup_text(r.meta) or '-'} "
        f"| {_f(r.fps_mean)} ({_f(r.fps_min, '.0f')}-{_f(r.fps_max, '.0f')}) "
        f"| {_f(r.processed_ratio * 100, '.0f')} "
        f"| {_f(r.inference.mean)} / {_f(r.inference.p95)} "
        f"| {_f(r.display.mean)} "
        f"| {_f(r.valid_ratio * 100, '.0f')} "
        f"| {_f(r.knee_noise_deg, '.2f')} "
        f"| {_f(r.knee_drift_deg, '.1f')} "
        f"| {_f(_cv_percent(r.sharpness), '.0f')} "
        f"| {_f(r.brightness.min, '.0f')}-{_f(r.brightness.max, '.0f')} |"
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
    p.add_argument("--angle", choices=tuple(ANGLE_COLUMNS), default="raw",
                   help="knee angle column for noise and drift (default raw)")
    p.add_argument("--markdown", action="store_true",
                   help="print a README table (one row per run) instead of the report")
    args = p.parse_args(argv)

    reports = []
    for path in args.csv:
        run = load_run(path)
        source = fill_quality_from_video(run, path)
        run = select_window(run, args.start, args.end)
        if len(run["timestamp_s"]) == 0:
            print(f"{path}: no frames in the selected time window.", file=sys.stderr)
            return 1
        reports.append(analyze(run, Path(path).stem, load_metadata(path), source,
                               angle=args.angle))

    if args.markdown:
        print(MARKDOWN_HEADER)
        for r in reports:
            print(markdown_row(r))
    else:
        print("\n\n".join(format_report(r) for r in reports))
    return 0


if __name__ == "__main__":
    sys.exit(main())
