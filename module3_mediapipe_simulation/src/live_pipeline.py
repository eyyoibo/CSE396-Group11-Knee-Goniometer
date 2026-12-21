"""
Live Pipeline — Camera -> MediaPipe -> Knee Angle -> Overlay -> Display + CSV

Runs the complete Module 3 chain on a live camera or a recorded video:

    CameraCapture -> PoseDetector (MediaPipe Pose Landmarker, VIDEO mode)
    -> LandmarkSmoother (One Euro per landmark coordinate, issue #77)
    -> camera-facing leg selection -> pixel conversion -> AngleCalculator
    -> optional OnlineMedianFilter + OnlineButterworthFilter (causal, for display)
    -> SimulationRenderer
    -> window (video + side panel) + CSV log

Usage (from the repository root, after
``python scripts/download_pose_model.py``)::

    python -m module3_mediapipe_simulation.src.live_pipeline --camera 0 --csv out.csv
    python -m module3_mediapipe_simulation.src.live_pipeline --video trial.mp4 --csv out.csv
    python -m module3_mediapipe_simulation.src.live_pipeline --side left --no-display ...
    python -m module3_mediapipe_simulation.src.live_pipeline --camera 0 --csv run.csv \
        --record run.mp4 --note "lab, ceiling light, 3 m"   # measurement run

Press 'q' or ESC in the window (or Ctrl+C in the terminal) to stop, 'c' to
reset the panel's Min / Max.
The side panel (leg-shaped angle gauge, 10 s plot, session range) is drawn
to the right of the video; ``--no-panel`` shows the video only.

The CSV keeps the RAW per-frame angle (from the unsmoothed landmarks) next to
the smoothed and the displayed one. The final camera-vs-encoder
comparison (Module 2) should filter the raw column offline with the
zero-phase AngleCalculator.apply_butterworth_filter, not use the causal
display filter.

Each CSV row also carries the loop timing (capture, pose inference and
display time in ms, measured FPS) and the visibility of hip, knee and ankle,
and a ``<csv>.meta.json`` file next to the CSV records the camera, backend,
resolution, model and settings of the run. ``scripts/analyze_camera_run.py``
turns both into FPS, inference-time and jitter figures.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import csv
import dataclasses
import datetime
import json
import math
import platform
import sys
import time
from collections import deque
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Deque, Dict, List, Optional, Sequence, Tuple

from .angle_calculator import (
    MAX_CUTOFF_RATIO,
    MAX_SAMPLE_RATE_HZ,
    MIN_SAMPLE_RATE_HZ,
    AngleCalculator,
    OnlineButterworthFilter,
    OnlineMedianFilter,
)
from .landmark_filter import (
    ANGLE_BETA,
    ANGLE_D_CUTOFF_HZ,
    ANGLE_MIN_CUTOFF_HZ,
    DEFAULT_BETA,
    DEFAULT_MIN_CUTOFF_HZ,
    DEFAULT_RESET_GAP_S,
    LandmarkSmoother,
    OneEuroFilter,
    SteadyReadout,
)
from .camera_controls import parse_setting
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
    # Loop timing and per-landmark visibility (camera baseline, issue #74).
    "capture_ms",
    "inference_ms",
    "display_ms",
    "fps",
    "hip_visibility",
    "knee_visibility",
    "ankle_visibility",
    # Image quality of the raw frame (focus and exposure drift, issue #75).
    "sharpness",
    "brightness",
    # Knee angle from the One Euro smoothed landmarks, before the display
    # filter (issue #77).
    "angle_smoothed_deg",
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
    # 'hip', 'knee', 'ankle' -> visibility of that landmark on the measured side
    landmark_visibility: Dict[str, float] = field(default_factory=dict)
    # Angles from the smoothed landmarks (= the raw ones without smoothing), NaN if invalid
    angle_smoothed_deg: float = float("nan")
    ankle_smoothed_deg: float = float("nan")


@dataclass
class FrameTiming:
    """Where one loop iteration spent its time (all in milliseconds)."""

    capture_ms: float = float("nan")  # waiting for and reading the camera frame
    inference_ms: float = float("nan")  # MediaPipe detect_for_video incl. BGR->RGB
    display_ms: float = float("nan")  # overlay, side panel, imshow and waitKey
    fps: float = float("nan")  # FpsMeter value after this frame
    sharpness: float = float("nan")  # variance of the Laplacian (camera_capture.frame_quality)
    brightness: float = float("nan")  # mean grey level, 0..255


def analyze_landmarks(
    landmarks: Optional[Sequence[Any]],
    detector: PoseDetector,
    calculator: AngleCalculator,
    width: int,
    height: int,
    side: str = "auto",
    visibility_threshold: float = 0.6,
    smoothed: Optional[Sequence[Any]] = None,
) -> Optional[FrameAnalysis]:
    """
    Turns one frame's MediaPipe landmarks into knee and ankle angles.

    Pure function of its inputs (apart from the detector's side-selection and
    visibility hysteresis), so it is unit-tested without a camera or a model.

    Args:
        landmarks: 33 normalized landmarks, or None if no person was found.
        side: 'left', 'right' or 'auto' (camera-facing leg by visibility).
        visibility_threshold: Minimum visibility for each of hip/knee/ankle to become
            valid; once valid, a leg stays valid down to the detector's hysteresis
            (threshold - 0.2 by default).
        smoothed: The same frame's landmarks after LandmarkSmoother, or None.
            The raw angles (``angle_deg``, ``ankle_deg``) always come from
            ``landmarks``, so the accuracy metrics see the unfiltered
            measurement; ``angle_smoothed_deg``, ``ankle_smoothed_deg`` and
            the drawn ``pixels`` come from ``smoothed``. Leg choice and
            validity use the raw visibilities (smoothing keeps them).

    Returns:
        FrameAnalysis, or None if ``landmarks`` is None.
    """
    if landmarks is None:
        detector.reset_visibility()  # a returning person must reach the threshold again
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
    visible = detector.check_visibility((hip, knee, ankle), visibility_threshold,
                                        key=f"{chosen} knee")
    valid = visible and math.isfinite(angle)
    ankle_angle = calculator.compute_ankle_angle(pixels["knee"], pixels["ankle"], pixels["foot"])
    ankle_valid = detector.check_visibility((knee, ankle, foot), visibility_threshold,
                                            key=f"{chosen} ankle") \
        and math.isfinite(ankle_angle)
    smooth_angle, smooth_ankle = angle, ankle_angle
    if smoothed is not None:
        s_hip, s_knee, s_ankle = detector.get_knee_landmarks(smoothed, chosen)
        s_foot = detector.get_foot_index_landmark(smoothed, chosen)
        pixels = {
            "hip": to_pixels(s_hip, width, height),
            "knee": to_pixels(s_knee, width, height),
            "ankle": to_pixels(s_ankle, width, height),
            "foot": to_pixels(s_foot, width, height),
        }
        smooth_angle = calculator.compute_angle(pixels["hip"], pixels["knee"], pixels["ankle"])
        smooth_ankle = calculator.compute_ankle_angle(pixels["knee"], pixels["ankle"],
                                                      pixels["foot"])
    return FrameAnalysis(
        side=chosen,
        visibility=min(hip.visibility, knee.visibility, ankle.visibility),
        angle_deg=angle if valid else float("nan"),
        valid=valid,
        pixels=pixels,
        ankle_deg=ankle_angle if ankle_valid else float("nan"),
        ankle_valid=ankle_valid,
        landmark_visibility={
            "hip": float(hip.visibility),
            "knee": float(knee.visibility),
            "ankle": float(ankle.visibility),
        },
        angle_smoothed_deg=smooth_angle if valid and math.isfinite(smooth_angle)
        else float("nan"),
        ankle_smoothed_deg=smooth_ankle if ankle_valid and math.isfinite(smooth_ankle)
        else float("nan"),
    )


def scale_analysis(result: Optional[FrameAnalysis], scale: float) -> Optional[FrameAnalysis]:
    """The same analysis with its pixel positions scaled, to draw on a resized frame."""
    if result is None or scale == 1.0:
        return result
    return dataclasses.replace(
        result, pixels={k: (x * scale, y * scale) for k, (x, y) in result.pixels.items()})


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


def _fmt_ms(value: float) -> str:
    return f"{value:.2f}" if math.isfinite(value) else ""


def _csv_row(rel_ts: float, frame_idx: int, result: Optional[FrameAnalysis],
             raw: float, filtered: float, ankle_filtered: float = float("nan"),
             timing: Optional[FrameTiming] = None) -> list:
    """One CSV row in CSV_COLUMNS order; missing values are left empty."""
    ankle_raw = result.ankle_deg if result else float("nan")
    timing = timing or FrameTiming()
    vis = result.landmark_visibility if result else {}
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
        _fmt_ms(timing.capture_ms),
        _fmt_ms(timing.inference_ms),
        _fmt_ms(timing.display_ms),
        _fmt_ms(timing.fps),
        *(f"{vis[k]:.3f}" if k in vis else "" for k in ("hip", "knee", "ankle")),
        _fmt_ms(timing.sharpness),
        _fmt_ms(timing.brightness),
        _fmt(result.angle_smoothed_deg if result else float("nan")),
    ]


def load_csv_timestamps(csv_path: str) -> List[float]:
    """The ``timestamp_s`` column of a live_pipeline CSV, one value per frame."""
    with open(csv_path, newline="") as f:
        return [float(row["timestamp_s"]) for row in csv.DictReader(f)]


class RecordedTimestamps:
    """
    Replays a ``--record`` video with the true frame times of its run.

    The recorder stores the video at the camera's nominal FPS, but the loop
    may have processed fewer frames per second (e.g. 21 instead of 30), so
    the video's own clock runs fast. The CSV of the same run has exactly one
    row per recorded frame, in order, with the real time of each frame; this
    wrapper hands those times out instead, and reports the real mean rate as
    ``fps`` so the display filter is designed for the right sample rate.
    """

    def __init__(self, camera: Any, timestamps: Sequence[float]) -> None:
        if len(timestamps) < 2:
            raise ValueError("The timestamp CSV needs at least two frames.")
        self._camera = camera
        self._timestamps = list(timestamps)
        self._index = 0
        span = self._timestamps[-1] - self._timestamps[0]
        self.fps = (len(self._timestamps) - 1) / span if span > 0 else camera.fps
        self.extra_frames = 0  # video frames left over after the last timestamp
        self.video_ended = False  # the video ran out (not stopped by the user)

    def __getattr__(self, name: str) -> Any:
        return getattr(self._camera, name)  # width, height, backend_name, ...

    def read_frame(self) -> Tuple[bool, Any, float]:
        ok, frame, _ = self._camera.read_frame()
        if not ok or frame is None:
            self.video_ended = True
            return False, None, 0.0
        if self._index >= len(self._timestamps):
            self.extra_frames += 1
            return False, None, 0.0
        ts = self._timestamps[self._index]
        self._index += 1
        return True, frame, ts

    @property
    def frames_matched(self) -> bool:
        """
        False if the video and the CSV disagree: frames left over after the
        last timestamp, or the video ending before the CSV does. Stopping the
        replay early with 'q' is not a mismatch.
        """
        if self.extra_frames:
            return False
        return not self.video_ended or self._index == len(self._timestamps)


def metadata_path(csv_path: str) -> Path:
    """``run01.csv`` -> ``run01.meta.json`` (same folder)."""
    p = Path(csv_path)
    return p.with_name(p.stem + ".meta.json")


def _package_version(name: str) -> str:
    try:
        from importlib.metadata import version

        return version(name)
    except Exception:  # not installed, or no metadata
        return ""


def build_run_metadata(args: argparse.Namespace, camera: Any, model_path: Path,
                       frame_count: int, duration_s: float,
                       started_at: str) -> Dict[str, Any]:
    """
    Everything needed to repeat a measurement run or compare two of them:
    source, backend, requested vs accepted resolution/FPS, model, filter
    settings, versions and the free-text note (room, light, distance).
    """
    return {
        "started_at": started_at,
        "note": args.note or "",
        "source": {
            "kind": "video" if args.video else "camera",
            "camera_index": None if args.video else args.camera,
            "video_path": args.video,
            "timestamps": args.timestamps,
            "backend": getattr(camera, "backend_name", ""),
            "backend_requested": args.backend,
        },
        "camera_controls": camera.control_summary() if hasattr(camera, "control_summary")
        else {},
        "requested": {"width": args.width, "height": args.height, "fps": args.fps},
        "actual": {
            "width": camera.width,
            "height": camera.height,
            "driver_fps": round(float(camera.fps or 0.0), 3),
        },
        "model": model_path.name,
        "settings": {
            "side": args.side,
            "visibility": args.visibility,
            "min_detection": args.min_detection,
            "min_tracking": args.min_tracking,
            "cutoff_hz": args.cutoff,
            "median": args.median,
            "angle_filter": {"min_cutoff_hz": args.angle_min_cutoff,
                             "beta": args.angle_beta} if args.angle_min_cutoff > 0 else None,
            "rotate": args.rotate,
            "landmark_smoothing": None if args.no_landmark_smoothing else {
                "min_cutoff_hz": args.landmark_min_cutoff, "beta": args.landmark_beta},
            "display": not args.no_display,
            "panel": not args.no_display and not args.no_panel,
            "record": args.record,
        },
        "result": {
            "frames": frame_count,
            "duration_s": round(duration_s, 3),
            # camera frames the loop was too slow for (threaded capture only)
            "frames_skipped": getattr(camera, "frames_skipped", 0),
        },
        "versions": {
            "python": platform.python_version(),
            "opencv": _package_version("opencv-python") or _package_version(
                "opencv-contrib-python"),
            "mediapipe": _package_version("mediapipe"),
            "platform": platform.platform(),
        },
    }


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
                cv2.putText(frame, f"Ankle: {ankle_filtered:+.0f} deg",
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
# After this long without a person, the window and the terminal say why
# (MediaPipe needs the head and torso to find a person, README).
NO_PERSON_HINT_S = 3.0
NO_PERSON_ADVICE = "show the body at least from shoulders to feet"
NO_PERSON_HINT = f"No person found: {NO_PERSON_ADVICE}"


class _Display:
    """
    Window with the annotated video and, unless disabled, the side panel.

    The panel's state is updated every frame (its plot needs every sample),
    but the panel image is drawn only every ``panel_every`` frames and reused
    in between: drawing it cost about 6 ms per frame, and its numbers cannot
    be read at 30 updates per second anyway. Keys are polled with
    ``cv2.pollKey`` where available: ``waitKey(1)`` waits for the Windows
    timer and cost about 5 ms per frame (issue #76).
    """

    def __init__(self, show_panel: bool, panel_every: int = 3) -> None:
        import cv2

        from .side_panel import PanelState
        from .simulation_renderer import SimulationRenderer

        self.renderer = SimulationRenderer()
        self.panel = PanelState() if show_panel else None
        self.panel_every = max(1, panel_every)
        self._panel_image: Any = None
        # Whole-degree numbers that change only when the angle really moved.
        self.knee_readout, self.ankle_readout = SteadyReadout(), SteadyReadout()
        self._poll = getattr(cv2, "pollKey", None) or (lambda: cv2.waitKey(1))
        # Resizable window: video + panel can be wider than a small screen.
        cv2.namedWindow(WINDOW_NAME, cv2.WINDOW_NORMAL)

    def show(self, frame: Any, result: Optional[FrameAnalysis], filtered: float,
             ankle_filtered: float, fps: float, rel_ts: float, frame_idx: int,
             hint: str = "") -> bool:
        """
        Draws and shows one frame; ``hint`` is written across the bottom of
        the video. Returns False when the user wants to quit.
        """
        import cv2
        import numpy as np

        from .side_panel import leg_direction, render_panel

        knee_shown = self.knee_readout.update(filtered)
        ankle_shown = self.ankle_readout.update(ankle_filtered)
        _draw(frame, self.renderer, result, knee_shown, fps, ankle_shown)
        if hint:
            h = frame.shape[0]
            cv2.rectangle(frame, (0, h - 34), (frame.shape[1], h), (0, 0, 0), -1)
            cv2.putText(frame, hint, (10, h - 11), cv2.FONT_HERSHEY_SIMPLEX,
                        0.5, (0, 220, 255), 1, cv2.LINE_AA)
        if self.panel is not None:
            self.panel.update(
                rel_ts, filtered, ankle_filtered,
                side=result.side if result else "",
                visibility=result.visibility if result else 0.0,
                fps=fps, frame_idx=frame_idx,
                direction=leg_direction(result.pixels) if result and result.valid else None,
                shown=knee_shown, ankle_shown=ankle_shown,
            )
            if (self._panel_image is None or frame_idx % self.panel_every == 0
                    or self._panel_image.shape[0] != frame.shape[0]):
                self._panel_image = render_panel(self.panel, frame.shape[0])
            frame = np.hstack((frame, self._panel_image))
        cv2.imshow(WINDOW_NAME, frame)
        key = self._poll() & 0xFF
        if key == ord("c") and self.panel is not None:
            self.panel.reset_range()
        return key not in (ord("q"), 27)

    def close(self) -> None:
        import cv2

        cv2.destroyAllWindows()


class DisplaySmoother:
    """
    Causal display smoothing of one angle, used by the pipeline and by
    Module 2's camera view (PoseStream), in this order (each stage optional):

    1. a running median removes single-frame spikes (``median_window`` > 1);
    2. a low-pass Butterworth filter (``cutoff_hz`` > 0) that follows the
       measured frame rate: :meth:`set_rate` redesigns it when the rate
       differs from its design rate by more than 25 % (issue #78), with the
       cutoff limited to 0.45 x the rate;
    3. an adaptive One Euro filter on the angle (``angle_min_cutoff_hz`` > 0):
       strong smoothing while the knee is still, little lag as soon as it
       moves. It works on the frames' real timestamps and restarts after a
       gap of more than 0.5 s.

    Call it with each new angle and the frame's time in seconds.
    """

    def __init__(self, cutoff_hz: float, fs: float, median_window: int = 1,
                 angle_min_cutoff_hz: float = 0.0, angle_beta: float = ANGLE_BETA,
                 angle_d_cutoff_hz: float = ANGLE_D_CUTOFF_HZ) -> None:
        self.median = OnlineMedianFilter(median_window) if median_window > 1 else None
        self.low_pass: Optional[OnlineButterworthFilter] = None
        if cutoff_hz > 0:
            fs = min(max(fs, MIN_SAMPLE_RATE_HZ), MAX_SAMPLE_RATE_HZ)
            self.low_pass = OnlineButterworthFilter(
                cutoff_hz=min(cutoff_hz, MAX_CUTOFF_RATIO * fs), fs=fs)
            self.low_pass.cutoff_hz = cutoff_hz  # what set_rate aims for
        self.adaptive: Optional[OneEuroFilter] = None
        if angle_min_cutoff_hz > 0:
            self.adaptive = OneEuroFilter(angle_min_cutoff_hz, angle_beta, angle_d_cutoff_hz)
        self._fs = fs if fs > 0 else 30.0
        self._t = 0.0  # own clock when the caller gives no time
        self._last_valid_t = -math.inf

    def __call__(self, value: float, t: Optional[float] = None) -> float:
        if t is None:
            self._t += 1.0 / self._fs
            t = self._t
        if self.median is not None:
            value = self.median.update(value)
        if self.low_pass is not None:
            value = self.low_pass.update(value)
        if self.adaptive is not None and math.isfinite(value):
            if t - self._last_valid_t > DEFAULT_RESET_GAP_S:
                self.adaptive.reset()  # do not blend in an angle from before a gap
            self._last_valid_t = t
            value = self.adaptive.update(value, t)
        return value

    def set_rate(self, fs: float) -> bool:
        """Measured frame rate (Hz); True if the low-pass filter was redesigned."""
        return self.low_pass.set_sample_rate(fs) if self.low_pass is not None else False


def make_display_smoother(cutoff_hz: float, fs: float,
                          median_window: int = 5) -> DisplaySmoother:
    """A DisplaySmoother (kept for existing callers)."""
    return DisplaySmoother(cutoff_hz, fs, median_window)


class RateMeter(FpsMeter):
    """
    Frame rate from the frames' own timestamps, for the display filters: in a
    replay the processing speed is not the rate of the data. ``ready`` once
    the window is full, so a rate from two or three frames is not used.
    """

    @property
    def ready(self) -> bool:
        return len(self._times) == self._times.maxlen

    @property
    def rate(self) -> float:
        """The current rate without adding a frame (0 before two frames)."""
        if len(self._times) < 2:
            return 0.0
        span = self._times[-1] - self._times[0]
        return (len(self._times) - 1) / span if span > 0 else 0.0


def _process_frames(args: argparse.Namespace, camera: Any, detector: PoseDetector,
                    writer: Any, display: Optional[_Display],
                    recorder: Any = None) -> Tuple[int, float]:
    """
    Reads frames until the source ends or the user quits.

    Returns:
        (frame count, time of the last frame relative to the first, in s).
    """
    from .camera_capture import frame_quality  # imports OpenCV

    calculator = AngleCalculator()
    fs = camera.fps or 30.0
    knee_smoother = DisplaySmoother(args.cutoff, fs, args.median,
                                    args.angle_min_cutoff, args.angle_beta)
    ankle_smoother = DisplaySmoother(args.cutoff, fs, args.median,
                                     args.angle_min_cutoff, args.angle_beta)
    rate_meter = RateMeter()
    landmark_smoother = None if args.no_landmark_smoothing else LandmarkSmoother(
        args.landmark_min_cutoff, args.landmark_beta)
    fps_meter = FpsMeter()
    frame_idx = 0
    rel_ts = 0.0
    t0: Optional[float] = None
    clock = time.perf_counter
    last_person_ts = 0.0  # time a person was last found
    last_hint_ts = -math.inf
    try:
        while True:
            timing = FrameTiming()
            t_start = clock()
            ok, frame, ts = camera.read_frame()
            timing.capture_ms = (clock() - t_start) * 1000.0
            if not ok or frame is None:
                break
            if t0 is None:
                t0 = ts
            rel_ts = ts - t0
            h, w = frame.shape[:2]
            if recorder is not None:
                recorder.write(frame)  # raw frame, before the overlay is drawn
            if writer:
                timing.sharpness, timing.brightness = frame_quality(frame)

            t_start = clock()
            landmarks = detector.detect_landmarks(frame, int(round(rel_ts * 1000)))
            timing.inference_ms = (clock() - t_start) * 1000.0
            smoothed = landmark_smoother.update(landmarks, rel_ts) if landmark_smoother else None
            result = analyze_landmarks(
                landmarks, detector, calculator, w, h, args.side, args.visibility, smoothed
            )
            hint = ""
            if landmarks is not None:
                last_person_ts = rel_ts
            elif rel_ts - last_person_ts >= NO_PERSON_HINT_S:
                hint = NO_PERSON_HINT
                if rel_ts - last_hint_ts >= 10.0:
                    print(f"{rel_ts:5.1f} s: no person found for "
                          f"{rel_ts - last_person_ts:.0f} s; {NO_PERSON_ADVICE}.")
                    last_hint_ts = rel_ts
            raw = result.angle_deg if result else float("nan")
            rate = rate_meter.tick(rel_ts)
            if rate_meter.ready:
                knee_smoother.set_rate(rate)
                ankle_smoother.set_rate(rate)
            filtered = knee_smoother(result.angle_smoothed_deg if result else float("nan"),
                                     rel_ts)
            ankle_filtered = ankle_smoother(
                result.ankle_smoothed_deg if result else float("nan"), rel_ts)
            fps = fps_meter.tick()
            timing.fps = fps

            keep_going = True
            t_start = clock()
            if display is None:
                if frame_idx % 30 == 0:
                    print(f"frame {frame_idx}  fps {fps:5.1f}  angle {_fmt(filtered) or '-'}")
            else:
                keep_going = display.show(frame, result, filtered, ankle_filtered, fps,
                                          rel_ts, frame_idx, hint=hint)
            timing.display_ms = (clock() - t_start) * 1000.0

            if writer:
                writer.writerow(_csv_row(rel_ts, frame_idx, result, raw, filtered,
                                         ankle_filtered, timing))
            frame_idx += 1
            if not keep_going or (args.duration and rel_ts >= args.duration):
                break
    except KeyboardInterrupt:  # Ctrl+C in the terminal: stop like 'q'
        print("Stopped with Ctrl+C.")
    return frame_idx, rel_ts


def run(args: argparse.Namespace) -> int:
    from .camera_capture import CameraCapture
    from .camera_controls import ControlSettings

    if args.timestamps and not args.video:
        print("--timestamps needs --video (it replays a recorded run).", file=sys.stderr)
        return 2
    source = args.video if args.video else args.camera
    controls = ControlSettings(exposure=args.exposure, white_balance=args.white_balance,
                               focus=args.focus)
    camera: Any = CameraCapture(source, width=args.width, height=args.height, fps=args.fps,
                                backend=args.backend, controls=controls,
                                threaded=not args.no_capture_thread, rotate=args.rotate)
    if not camera.start():
        print(f"Could not open video source: {source}", file=sys.stderr)
        return 1
    if args.timestamps:
        camera = RecordedTimestamps(camera, load_csv_timestamps(args.timestamps))

    detector = PoseDetector(
        model_path=args.model,
        min_detection_confidence=args.min_detection,
        min_tracking_confidence=args.min_tracking,
    )
    started_at = datetime.datetime.now().astimezone().isoformat(timespec="seconds")
    if args.csv:
        Path(args.csv).parent.mkdir(parents=True, exist_ok=True)
    csv_file = open(args.csv, "w", newline="") if args.csv else None
    writer = csv.writer(csv_file) if csv_file else None
    if writer:
        writer.writerow(CSV_COLUMNS)

    backend = f" via {camera.backend_name}" if camera.backend_name else ""
    print(f"Source opened: {camera.width}x{camera.height} @ {camera.fps:.1f} FPS{backend}")
    if camera.control_report is not None:
        print(f"Camera controls: {camera.control_report.summary()}")
        for name, r in camera.control_report.results.items():
            if r.detail and r.mode in ("rejected", "unsupported"):
                print(f"  {name}: {r.detail}")
    print("Running. Stop with 'q' in the window or Ctrl+C here.")
    display: Optional[_Display] = None
    recorder: Any = None
    frame_count, duration_s = 0, 0.0
    try:
        if args.record:
            from .video_recorder import VideoRecorder

            recorder = VideoRecorder(args.record, camera.width, camera.height, camera.fps)
            recorder.start()
        if not args.no_display:
            display = _Display(show_panel=not args.no_panel)
        frame_count, duration_s = _process_frames(args, camera, detector, writer,
                                                  display, recorder)
    finally:
        camera.stop()
        detector.close()
        if recorder is not None:
            recorder.stop()
        if csv_file:
            csv_file.close()
            meta = build_run_metadata(args, camera, detector.model_path, frame_count,
                                      duration_s, started_at)
            metadata_path(args.csv).write_text(json.dumps(meta, indent=2), encoding="utf-8")
        if display:
            display.close()

    print(f"Processed {frame_count} frames.")
    if isinstance(camera, RecordedTimestamps) and not camera.frames_matched:
        print("WARNING: the video and the --timestamps CSV do not have the same number "
              "of frames; the replay times are not reliable.", file=sys.stderr)
    if args.csv:
        print(f"CSV: {args.csv}  (run info: {metadata_path(args.csv)})")
    if args.record:
        print(f"Video: {args.record}")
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
    # 640x480: MediaPipe takes the same ~30 ms at 1280x720 (it scales the image
    # down itself), but drawing costs more and camera 0 only delivers 10 instead
    # of 15 FPS at 720p (issue #76).
    p.add_argument("--width", type=int, default=640)
    p.add_argument("--height", type=int, default=480)
    p.add_argument("--fps", type=int, default=30)
    p.add_argument("--visibility", type=float, default=0.6, help="min landmark visibility")
    p.add_argument("--min-detection", type=float, default=0.5)
    p.add_argument("--min-tracking", type=float, default=0.5)
    # Defaults from the baseline recordings (README): the landmark filter
    # halves the jitter of the raw angle (issue #77); the adaptive angle
    # filter halves the slow wander that is left while the leg is still,
    # for 50 ms more lag in movement. A low-pass or a median on top only
    # adds lag.
    p.add_argument("--landmark-min-cutoff", type=float, default=DEFAULT_MIN_CUTOFF_HZ,
                   help="One Euro cutoff of a still landmark (Hz); lower = smoother")
    p.add_argument("--landmark-beta", type=float, default=DEFAULT_BETA,
                   help="One Euro speed coefficient; higher = less lag in fast movement")
    p.add_argument("--no-landmark-smoothing", action="store_true",
                   help="compute the displayed angle from the raw landmarks")
    p.add_argument("--angle-min-cutoff", type=float, default=ANGLE_MIN_CUTOFF_HZ,
                   help="adaptive angle filter: cutoff while the knee is still "
                        "(Hz, 0 = off; lower = calmer)")
    p.add_argument("--angle-beta", type=float, default=ANGLE_BETA,
                   help="adaptive angle filter: speed coefficient (higher = less lag)")
    p.add_argument("--cutoff", type=float, default=0.0,
                   help="display low-pass cutoff (Hz, 0 = off)")
    p.add_argument("--median", type=int, default=1,
                   help="display median window in frames (1 = off)")
    p.add_argument("--no-display", action="store_true", help="run without a window")
    p.add_argument("--no-panel", action="store_true",
                   help="hide the side panel (leg gauge, plot, Min/Max/ROM)")
    p.add_argument("--record", type=str, default=None,
                   help="also save the raw camera frames to this video (.mp4/.avi/.mkv)")
    p.add_argument("--backend", choices=("auto", "msmf", "dshow"), default="auto",
                   help="capture backend (Windows: msmf = Media Foundation, dshow = DirectShow)")
    p.add_argument("--exposure", type=parse_setting, default="lock",
                   help="'lock' (default: settle, then hold), 'auto' or a driver value (e.g. -6)")
    p.add_argument("--white-balance", type=parse_setting, default="lock",
                   help="'lock' (default), 'auto' or a temperature in kelvin")
    p.add_argument("--focus", type=parse_setting, default="lock",
                   help="'lock' (default: autofocus off), 'auto' or a driver focus value")
    p.add_argument("--rotate", type=int, choices=(0, 90, 180, 270), default=0,
                   help="rotate every frame clockwise by this many degrees, for a camera "
                        "that delivers its image upside down (180) or sideways")
    p.add_argument("--duration", type=float, default=None,
                   help="stop after this many seconds of video (measurement runs)")
    p.add_argument("--no-capture-thread", action="store_true",
                   help="read the camera in the processing loop instead of a background "
                        "thread that keeps the newest frame")
    p.add_argument("--timestamps", type=str, default=None,
                   help="with --video: use the frame times of this run CSV (the CSV "
                        "written together with a --record video)")
    p.add_argument("--note", type=str, default="",
                   help="free text saved in the run info: room, light, camera distance")
    return p


def main(argv: Optional[Sequence[str]] = None) -> int:
    try:
        return run(build_arg_parser().parse_args(argv))
    except FileNotFoundError as exc:
        print(exc, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
