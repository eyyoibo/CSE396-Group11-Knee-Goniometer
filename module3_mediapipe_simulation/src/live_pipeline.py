"""
Live Pipeline — Camera -> MediaPipe -> Knee Angle -> Overlay -> Display + CSV

Runs the complete Module 3 chain on a live camera or a recorded video:

    CameraCapture -> PoseDetector (MediaPipe Pose Landmarker, VIDEO mode)
    -> camera-facing leg selection -> pixel conversion -> AngleCalculator
    -> OnlineMedianFilter + OnlineButterworthFilter (causal, for display)
    -> SimulationRenderer
    -> window (video + side panel) + CSV log

Usage (from the repository root, after
``python scripts/download_pose_model.py``)::

    python -m module3_mediapipe_simulation.src.live_pipeline --camera 0 --csv out.csv
    python -m module3_mediapipe_simulation.src.live_pipeline --video trial.mp4 --csv out.csv
    python -m module3_mediapipe_simulation.src.live_pipeline --side left --no-display ...

Press 'q' or ESC in the window to stop, 'c' to reset the panel's Min / Max.
The side panel (leg-shaped angle gauge, 10 s plot, session range) is drawn
to the right of the video; ``--no-panel`` shows the video only.

The CSV keeps the RAW per-frame angle. The final camera-vs-encoder
comparison (Module 2) should filter the raw column offline with the
zero-phase AngleCalculator.apply_butterworth_filter, not use the causal
display filter.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import csv
import math
import sys
import time
from collections import deque
from dataclasses import dataclass
from typing import Any, Callable, Deque, Dict, Optional, Sequence, Tuple

from .angle_calculator import AngleCalculator, OnlineButterworthFilter, OnlineMedianFilter
from .pose_detector import PoseDetector, to_pixels

CSV_COLUMNS = (
    "timestamp_s",
    "frame",
    "side",
    "visibility",
    "angle_raw_deg",
    "angle_filtered_deg",
    "valid",
    "ankle_raw_deg",
    "ankle_filtered_deg",
    "ankle_valid",
)


@dataclass
class FrameAnalysis:
    """Result of analysing one frame's landmarks."""

    side: str
    visibility: float  # minimum visibility of hip, knee, ankle
    angle_deg: float  # NaN if not computable
    valid: bool  # all three landmarks above the visibility threshold
    pixels: Dict[str, Tuple[float, float]]  # 'hip', 'knee', 'ankle', 'foot' -> (x_px, y_px)
    ankle_deg: float = float("nan")  # + dorsiflexion / - plantarflexion, NaN if invalid
    ankle_valid: bool = False  # knee, ankle and foot index above the threshold


def analyze_landmarks(
    landmarks: Optional[Sequence[Any]],
    detector: PoseDetector,
    calculator: AngleCalculator,
    width: int,
    height: int,
    side: str = "auto",
    visibility_threshold: float = 0.6,
) -> Optional[FrameAnalysis]:
    """
    Turns one frame's MediaPipe landmarks into knee and ankle angles.

    Pure function of its inputs (apart from the detector's side-selection
    hysteresis), so it is unit-tested without a camera or a model.

    Args:
        landmarks: 33 normalized landmarks, or None if no person was found.
        side: 'left', 'right' or 'auto' (camera-facing leg by visibility).
        visibility_threshold: Minimum visibility for each of hip/knee/ankle.

    Returns:
        FrameAnalysis, or None if ``landmarks`` is None.
    """
    if landmarks is None:
        return None

    chosen = detector.select_camera_facing_side(landmarks) if side == "auto" else side
    hip, knee, ankle = detector.get_knee_landmarks(landmarks, chosen)
    foot = detector.get_foot_index_landmark(landmarks, chosen)
    pixels = {
        "hip": to_pixels(hip, width, height),
        "knee": to_pixels(knee, width, height),
        "ankle": to_pixels(ankle, width, height),
        "foot": to_pixels(foot, width, height),
    }
    angle = calculator.compute_angle(pixels["hip"], pixels["knee"], pixels["ankle"])
    visible = detector.check_visibility((hip, knee, ankle), visibility_threshold)
    valid = visible and math.isfinite(angle)
    ankle_angle = calculator.compute_ankle_angle(pixels["knee"], pixels["ankle"], pixels["foot"])
    ankle_valid = detector.check_visibility((knee, ankle, foot), visibility_threshold) \
        and math.isfinite(ankle_angle)
    return FrameAnalysis(
        side=chosen,
        visibility=min(hip.visibility, knee.visibility, ankle.visibility),
        angle_deg=angle if valid else float("nan"),
        valid=valid,
        pixels=pixels,
        ankle_deg=ankle_angle if ankle_valid else float("nan"),
        ankle_valid=ankle_valid,
    )


class FpsMeter:
    """Processing frame rate over a sliding window of recent frames."""

    def __init__(self, window: int = 30) -> None:
        self._times: Deque[float] = deque(maxlen=window)

    def tick(self, now: Optional[float] = None) -> float:
        self._times.append(time.perf_counter() if now is None else now)
        if len(self._times) < 2:
            return 0.0
        span = self._times[-1] - self._times[0]
        return (len(self._times) - 1) / span if span > 0 else 0.0


def _fmt(value: float) -> str:
    return f"{value:.3f}" if math.isfinite(value) else ""


def _csv_row(rel_ts: float, frame_idx: int, result: Optional[FrameAnalysis],
             raw: float, filtered: float, ankle_filtered: float = float("nan")) -> list:
    ankle_raw = result.ankle_deg if result else float("nan")
    return [
        f"{rel_ts:.4f}",
        frame_idx,
        result.side if result else "",
        f"{result.visibility:.3f}" if result else "",
        _fmt(raw),
        _fmt(filtered),
        int(bool(result and result.valid)),
        _fmt(ankle_raw),
        _fmt(ankle_filtered),
        int(bool(result and result.ankle_valid)),
    ]


def _draw(frame: Any, renderer: Any, result: Optional[FrameAnalysis],
          filtered: float, fps: float, ankle_filtered: float = float("nan")) -> None:
    import cv2

    if result:
        px = {k: (int(round(x)), int(round(y))) for k, (x, y) in result.pixels.items()}
        renderer.draw_skeleton_overlay(frame, px)
        if result.ankle_valid:
            cv2.line(frame, px["ankle"], px["foot"], (0, 200, 255), 3)
            cv2.circle(frame, px["foot"], 6, (0, 200, 255), -1)
            if math.isfinite(ankle_filtered):
                cv2.putText(frame, f"Ankle: {ankle_filtered:+.1f} deg",
                            (px["ankle"][0] + 12, px["ankle"][1] + 28),
                            cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 200, 255), 2)
        if result.valid:
            renderer.draw_angle_arc(frame, px["hip"], px["knee"], px["ankle"], filtered)
        cv2.putText(frame, f"Side: {result.side}", (20, 40),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.8, (255, 255, 255), 2)
    renderer.draw_info_panel(
        frame,
        filtered if math.isfinite(filtered) else 0.0,
        result.visibility if result else 0.0,
        fps,
    )


WINDOW_NAME = "Knee Goniometer - MediaPipe"


class _Display:
    """Window with the annotated video and, unless disabled, the side panel."""

    def __init__(self, show_panel: bool) -> None:
        import cv2

        from .side_panel import PanelState
        from .simulation_renderer import SimulationRenderer

        self.renderer = SimulationRenderer()
        self.panel = PanelState() if show_panel else None
        # Resizable window: video + panel can be wider than a small screen.
        cv2.namedWindow(WINDOW_NAME, cv2.WINDOW_NORMAL)

    def show(self, frame: Any, result: Optional[FrameAnalysis], filtered: float,
             ankle_filtered: float, fps: float, rel_ts: float, frame_idx: int) -> bool:
        """Draws and shows one frame. Returns False when the user wants to quit."""
        import cv2
        import numpy as np

        from .side_panel import leg_direction, render_panel

        _draw(frame, self.renderer, result, filtered, fps, ankle_filtered)
        if self.panel is not None:
            self.panel.update(
                rel_ts, filtered, ankle_filtered,
                side=result.side if result else "",
                visibility=result.visibility if result else 0.0,
                fps=fps, frame_idx=frame_idx,
                direction=leg_direction(result.pixels) if result and result.valid else None,
            )
            frame = np.hstack((frame, render_panel(self.panel, frame.shape[0])))
        cv2.imshow(WINDOW_NAME, frame)
        key = cv2.waitKey(1) & 0xFF
        if key == ord("c") and self.panel is not None:
            self.panel.reset_range()
        return key not in (ord("q"), 27)

    def close(self) -> None:
        import cv2

        cv2.destroyAllWindows()


def make_display_smoother(cutoff_hz: float, fs: float,
                          median_window: int = 5) -> Callable[[float], float]:
    """
    Causal display smoothing, same chain as Module 2's camera view (PoseStream):
    a running median removes single-frame landmark spikes, then the low-pass
    Butterworth filter removes the remaining jitter. ``median_window`` 1 = no median.
    """
    median = OnlineMedianFilter(median_window) if median_window > 1 else None
    low_pass = OnlineButterworthFilter(cutoff_hz=cutoff_hz, fs=fs)
    return lambda value: low_pass.update(median.update(value) if median else value)


def _process_frames(args: argparse.Namespace, camera: Any, detector: PoseDetector,
                    writer: Any, display: Optional[_Display]) -> int:
    """Reads frames until the source ends or the user quits; returns the frame count."""
    calculator = AngleCalculator()
    fs = camera.fps or 30.0
    knee_smoother = make_display_smoother(args.cutoff, fs, args.median)
    ankle_smoother = make_display_smoother(args.cutoff, fs, args.median)
    fps_meter = FpsMeter()
    frame_idx = 0
    t0: Optional[float] = None
    while True:
        ok, frame, ts = camera.read_frame()
        if not ok or frame is None:
            break
        if t0 is None:
            t0 = ts
        rel_ts = ts - t0
        h, w = frame.shape[:2]

        landmarks = detector.detect_landmarks(frame, int(round(rel_ts * 1000)))
        result = analyze_landmarks(
            landmarks, detector, calculator, w, h, args.side, args.visibility
        )
        raw = result.angle_deg if result else float("nan")
        filtered = knee_smoother(raw)
        ankle_filtered = ankle_smoother(result.ankle_deg if result else float("nan"))
        fps = fps_meter.tick()

        if writer:
            writer.writerow(_csv_row(rel_ts, frame_idx, result, raw, filtered, ankle_filtered))

        if display is None:
            if frame_idx % 30 == 0:
                print(f"frame {frame_idx}  fps {fps:5.1f}  angle {_fmt(filtered) or '-'}")
        elif not display.show(frame, result, filtered, ankle_filtered, fps, rel_ts, frame_idx):
            break

        frame_idx += 1
    return frame_idx


def run(args: argparse.Namespace) -> int:
    from .camera_capture import CameraCapture

    source = args.video if args.video else args.camera
    camera = CameraCapture(source, width=args.width, height=args.height, fps=args.fps)
    if not camera.start():
        print(f"Could not open video source: {source}", file=sys.stderr)
        return 1

    detector = PoseDetector(
        model_path=args.model,
        min_detection_confidence=args.min_detection,
        min_tracking_confidence=args.min_tracking,
    )
    csv_file = open(args.csv, "w", newline="") if args.csv else None
    writer = csv.writer(csv_file) if csv_file else None
    if writer:
        writer.writerow(CSV_COLUMNS)

    print(f"Source opened: {camera.width}x{camera.height} @ {camera.fps:.1f} FPS")
    display: Optional[_Display] = None
    try:
        if not args.no_display:
            display = _Display(show_panel=not args.no_panel)
        frame_count = _process_frames(args, camera, detector, writer, display)
    finally:
        camera.stop()
        detector.close()
        if csv_file:
            csv_file.close()
        if display:
            display.close()

    print(f"Processed {frame_count} frames.")
    return 0


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Live MediaPipe knee angle pipeline (Module 3)")
    src = p.add_mutually_exclusive_group()
    src.add_argument("--camera", type=int, default=0, help="camera index (default 0)")
    src.add_argument("--video", type=str, help="analyse a recorded video file instead")
    p.add_argument("--side", choices=("auto", "left", "right"), default="auto",
                   help="leg to measure; 'auto' picks the camera-facing leg")
    p.add_argument("--csv", type=str, help="write per-frame results to this CSV file")
    p.add_argument("--model", type=str, default=None, help="path to pose_landmarker_*.task")
    p.add_argument("--width", type=int, default=1280)
    p.add_argument("--height", type=int, default=720)
    p.add_argument("--fps", type=int, default=30)
    p.add_argument("--visibility", type=float, default=0.6, help="min landmark visibility")
    p.add_argument("--min-detection", type=float, default=0.5)
    p.add_argument("--min-tracking", type=float, default=0.5)
    p.add_argument("--cutoff", type=float, default=3.0, help="display filter cutoff (Hz)")
    p.add_argument("--median", type=int, default=5,
                   help="display median window in frames (1 = off)")
    p.add_argument("--no-display", action="store_true", help="run without a window")
    p.add_argument("--no-panel", action="store_true",
                   help="hide the side panel (leg gauge, plot, Min/Max/ROM)")
    return p


def main(argv: Optional[Sequence[str]] = None) -> int:
    try:
        return run(build_arg_parser().parse_args(argv))
    except FileNotFoundError as exc:
        print(exc, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
