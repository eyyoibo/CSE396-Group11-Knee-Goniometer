"""
Static-hold accuracy analysis for Module 3 (camera knee angle vs reference).

Protocol: the subject holds the knee still at a sequence of reference angles
(e.g. 0, 30, 60, 90 degrees) for about 5 s each while live_pipeline.py records
a CSV. This script finds the still periods ("holds") automatically, averages
the camera angle in the middle of each hold and compares it with the
reference angles you measured with a goniometer.

Usage:
    python scripts/analyze_static_holds.py sag_diz_01.csv --ref 0 30 60 90
    python scripts/analyze_static_holds.py sag_diz_01.csv --ref 0 30 60 90 0 30 60 90 0 30 60 90
    python scripts/analyze_static_holds.py sag_diz_01.csv --ref 2 31 58 92 --plot sonuc.png

--ref lists the goniometer readings in the order the holds were performed.
If the number of detected holds differs from --ref, the script prints the
holds it found so you can adjust --min-hold / --max-std.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import csv
import math
import sys
from dataclasses import dataclass
from typing import List, Optional, Sequence

import numpy as np


@dataclass
class Hold:
    start_s: float
    end_s: float
    mean_deg: float
    std_deg: float
    n_frames: int


def load_csv(path: str):
    """Returns (timestamps, angles) of valid frames from a live_pipeline CSV."""
    ts, ang = [], []
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            if row.get("valid") != "1" or not row.get("angle_raw_deg"):
                continue
            ts.append(float(row["timestamp_s"]))
            ang.append(float(row["angle_raw_deg"]))
    return np.asarray(ts), np.asarray(ang)


def find_holds(
    t: np.ndarray,
    angle: np.ndarray,
    window_s: float = 1.0,
    max_std: float = 2.0,
    min_hold_s: float = 2.5,
    trim_s: float = 0.5,
    merge_gap_s: float = 0.5,
) -> List[Hold]:
    """
    Detects still periods: the rolling standard deviation over ``window_s``
    stays below ``max_std`` degrees for at least ``min_hold_s`` seconds.
    ``trim_s`` is cut from both ends of every hold before averaging, so the
    settling phase does not bias the mean.
    """
    if len(t) < 3:
        return []
    still = np.zeros(len(t), dtype=bool)
    j = 0
    for i in range(len(t)):
        while t[i] - t[j] > window_s:
            j += 1
        if t[i] - t[j] >= 0.5 * window_s and np.std(angle[j:i + 1]) < max_std:
            still[j:i + 1] = True

    # Contiguous still segments, merging short gaps (e.g. dropped frames).
    segments = []
    start = None
    for i, s in enumerate(still):
        if s and start is None:
            start = i
        elif not s and start is not None:
            segments.append([start, i - 1])
            start = None
    if start is not None:
        segments.append([start, len(t) - 1])
    merged: List[List[int]] = []
    for seg in segments:
        if merged and t[seg[0]] - t[merged[-1][1]] <= merge_gap_s and \
                abs(np.mean(angle[seg[0]:seg[1] + 1]) -
                    np.mean(angle[merged[-1][0]:merged[-1][1] + 1])) < max_std:
            merged[-1][1] = seg[1]
        else:
            merged.append(seg)

    holds = []
    for a, b in merged:
        if t[b] - t[a] < min_hold_s:
            continue
        mask = (t >= t[a] + trim_s) & (t <= t[b] - trim_s)
        if mask.sum() < 3:
            continue
        holds.append(Hold(float(t[a]), float(t[b]), float(angle[mask].mean()),
                          float(angle[mask].std()), int(mask.sum())))
    return holds


def summarize(holds: Sequence[Hold], refs: Sequence[float]) -> dict:
    errors = np.array([h.mean_deg - r for h, r in zip(holds, refs)])
    return {
        "mae": float(np.mean(np.abs(errors))),
        "rmse": float(np.sqrt(np.mean(errors ** 2))),
        "bias": float(np.mean(errors)),
        "max_abs": float(np.max(np.abs(errors))),
        "errors": errors,
    }


def save_plot(path: str, t, angle, holds, refs) -> None:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    fig, ax = plt.subplots(figsize=(10, 4))
    ax.plot(t, angle, lw=0.8, color="0.4", label="Camera (raw, valid frames)")
    for i, h in enumerate(holds):
        ax.axvspan(h.start_s, h.end_s, color="tab:blue", alpha=0.12)
        if refs is not None and i < len(refs):
            ax.hlines(refs[i], h.start_s, h.end_s, colors="tab:red", lw=2,
                      label="Reference" if i == 0 else None)
        ax.hlines(h.mean_deg, h.start_s, h.end_s, colors="tab:blue", lw=2,
                  linestyles="--", label="Camera hold mean" if i == 0 else None)
    ax.set_xlabel("Time (s)")
    ax.set_ylabel("Knee flexion (deg)")
    ax.grid(alpha=0.3)
    ax.legend(loc="upper left")
    fig.tight_layout()
    fig.savefig(path, dpi=150)


def main(argv: Optional[Sequence[str]] = None) -> int:
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("csv", help="CSV written by live_pipeline.py --csv")
    p.add_argument("--ref", type=float, nargs="+",
                   help="reference (goniometer) angles, in hold order")
    p.add_argument("--max-std", type=float, default=2.0,
                   help="max rolling std (deg) to count as still (default 2.0)")
    p.add_argument("--min-hold", type=float, default=2.5,
                   help="min hold duration in seconds (default 2.5)")
    p.add_argument("--plot", type=str, help="save a PNG plot to this path")
    args = p.parse_args(argv)

    t, angle = load_csv(args.csv)
    if len(t) == 0:
        print("No valid frames in the CSV.", file=sys.stderr)
        return 1
    holds = find_holds(t, angle, max_std=args.max_std, min_hold_s=args.min_hold)

    print(f"{len(t)} valid frames, {len(holds)} holds found\n")
    print(f"{'#':>2}  {'time (s)':>13}  {'camera':>8}  {'std':>5}  {'ref':>6}  {'error':>7}")
    refs = args.ref
    for i, h in enumerate(holds):
        ref = refs[i] if refs and i < len(refs) else math.nan
        err = h.mean_deg - ref
        print(f"{i + 1:>2}  {h.start_s:6.1f}-{h.end_s:6.1f}  {h.mean_deg:8.2f}  "
              f"{h.std_deg:5.2f}  {ref:6.1f}  {err:+7.2f}")

    if args.plot:
        save_plot(args.plot, t, angle, holds, refs)
        print(f"\nPlot saved to {args.plot}")

    if not refs:
        print("\nPass --ref to compute errors.")
        return 0
    if len(refs) != len(holds):
        print(f"\nWARNING: {len(holds)} holds found but {len(refs)} reference angles "
              "given. Check the plot; adjust --max-std / --min-hold or --ref.")
        return 2

    s = summarize(holds, refs)
    print(f"\nMAE  {s['mae']:.2f} deg")
    print(f"RMSE {s['rmse']:.2f} deg")
    print(f"Bias {s['bias']:+.2f} deg  (camera - reference)")
    print(f"Max  {s['max_abs']:.2f} deg")
    return 0


if __name__ == "__main__":
    sys.exit(main())
