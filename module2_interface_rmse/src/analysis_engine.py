"""
Statistical Discrepancy Engine — RMSE, MAE & Bland-Altman Analytics

Computes sliding-window and cumulative statistical discrepancy metrics
between rotary encoder angular telemetry and optical pose estimation series,
and exports the publication-quality Bland-Altman figure (issue_09). The
statistics are computed by libkg (core/src/agreement.c, see shared/libkg.py).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
from pathlib import Path
from typing import Dict, Optional, Sequence, Union

import numpy as np

from shared import libkg


class Agreement(ctypes.Structure):
    """kg_agreement_t: every value is NaN when ``n`` is 0."""
    _fields_ = [("n", ctypes.c_size_t)] + [(name, ctypes.c_double) for name in (
        "mae", "rmse", "bias", "sd", "upper_loa", "lower_loa", "peak_flexion",
        "peak_discrepancy", "peak_abs_discrepancy")]


_agreement = libkg.function("kg_agreement", None, ctypes.c_void_p, ctypes.c_void_p,
                            ctypes.c_size_t, ctypes.POINTER(Agreement))


def agreement(encoder: Union[np.ndarray, Sequence[float]],
              camera: Union[np.ndarray, Sequence[float]]) -> Agreement:
    """All statistics of the pairs in which both angles are finite."""
    enc = np.ascontiguousarray(encoder, dtype=float)
    cam = np.ascontiguousarray(camera, dtype=float)
    if enc.size != cam.size:
        raise ValueError(f"{enc.size} encoder and {cam.size} camera angles are not pairs")
    result = Agreement()
    _agreement(enc.ctypes.data, cam.ctypes.data, enc.size, result)
    return result


class AnalysisEngine:
    """
    Statistical engine for evaluating cross-modal kinematics tracking agreement.

    Default sliding window: 5.0 seconds (250 samples @ 50 Hz).
    """

    def __init__(self, window_seconds: float = 5.0, sample_rate_hz: float = 50.0) -> None:
        self.window_size = int(window_seconds * sample_rate_hz)
        self.encoder_buffer = []
        self.camera_buffer = []

    def compute_sliding_rmse(self, encoder_values: np.ndarray,
                             camera_values: np.ndarray) -> float:
        """
        Calculates Root Mean Square Error (RMSE) across the trailing window:
            RMSE = sqrt( (1/n) * sum((theta_cam_i - theta_enc_i)^2) )
        """
        result = agreement(encoder_values[-self.window_size:],
                           camera_values[-self.window_size:])
        return result.rmse if result.n else 0.0

    def compute_sliding_mae(self, encoder_values: np.ndarray,
                            camera_values: np.ndarray) -> float:
        """
        Calculates Mean Absolute Error (MAE) across the trailing window:
            MAE = (1/n) * sum(|theta_cam_i - theta_enc_i|)
        """
        result = agreement(encoder_values[-self.window_size:],
                           camera_values[-self.window_size:])
        return result.mae if result.n else 0.0

    def compute_bland_altman(self, encoder_series: np.ndarray,
                             camera_series: np.ndarray) -> Dict[str, float]:
        """
        Computes Bland-Altman method comparison parameters:
        - Mean difference (systematic bias, d_bar)
        - Standard deviation of differences (SD)
        - Upper 95% limit of agreement (d_bar + 1.96 * SD)
        - Lower 95% limit of agreement (d_bar - 1.96 * SD)
        """
        result = agreement(encoder_series, camera_series)
        return {name: getattr(result, name) if result.n else 0.0
                for name in ("bias", "sd", "upper_loa", "lower_loa")}

    def compute_peak_discrepancy(self, encoder_series: np.ndarray,
                                 camera_series: np.ndarray) -> Dict[str, float]:
        """
        Peak angle discrepancy at maximum flexion (issue_08).

        The point of maximum flexion is where the encoder - the reference
        measurement - reads its largest angle. Reported separately from the
        mean error because a camera that tracks mid-range well can still be
        several degrees off at the extreme of the movement, where the thigh
        and shank foreshorten most in a single camera view.

        Args:
            encoder_series: Encoder angles in degrees; NaN where unavailable.
            camera_series: Camera angles of the same pairs, same length.

        Returns:
            Dictionary with ``peak_flexion`` (the largest valid encoder
            angle), ``discrepancy`` (signed camera - encoder there) and
            ``abs_discrepancy``. All NaN when no valid pair exists.
        """
        same_length = len(encoder_series) == len(camera_series)
        result = agreement(encoder_series, camera_series) if same_length else agreement([], [])
        return {
            "peak_flexion": result.peak_flexion,
            "discrepancy": result.peak_discrepancy,
            "abs_discrepancy": result.peak_abs_discrepancy,
        }

    def export_bland_altman_plot(self, encoder_series: np.ndarray,
                                 camera_series: np.ndarray,
                                 output_path: Union[str, Path],
                                 title: Optional[str] = None,
                                 dpi: int = 200) -> Optional[Path]:
        """
        Writes the Bland-Altman scatter plot to a PNG file (issue_09).

        Mean of the two methods on x, their difference on y, with the bias
        and the 95 % limits of agreement drawn and annotated. Matplotlib is
        imported here, with the non-interactive Agg backend, so the module
        stays importable (and unit-testable) without a display and so the
        GUI's Qt event loop is never touched.

        Args:
            encoder_series: Encoder angles in degrees; NaN pairs are dropped.
            camera_series: Camera angles of the same pairs.
            output_path: Destination PNG; parent directories are created.
            title: Figure title; a default naming the sample count is used.
            dpi: Output resolution.

        Returns:
            The path written, or None if there was no valid pair to plot.
        """
        encoder_series = np.asarray(encoder_series, dtype=float)
        camera_series = np.asarray(camera_series, dtype=float)
        if encoder_series.size != camera_series.size or encoder_series.size == 0:
            return None
        valid = np.isfinite(encoder_series) & np.isfinite(camera_series)
        if not np.any(valid):
            return None

        enc = encoder_series[valid]
        cam = camera_series[valid]
        stats = self.compute_bland_altman(enc, cam)
        means = (enc + cam) / 2.0
        differences = cam - enc

        import matplotlib
        matplotlib.use("Agg", force=False)
        import matplotlib.pyplot as plt

        figure, axes = plt.subplots(figsize=(7.5, 5.0))
        axes.scatter(means, differences, s=8, alpha=0.35, color="#8E24AA",
                     edgecolors="none", label="Measurement pairs")
        for value, style, label in (
            (stats["bias"], "-", f"Bias {stats['bias']:+.2f}°"),
            (stats["upper_loa"], "--", f"+1.96 SD {stats['upper_loa']:+.2f}°"),
            (stats["lower_loa"], "--", f"-1.96 SD {stats['lower_loa']:+.2f}°"),
        ):
            axes.axhline(value, linestyle=style, linewidth=1.4, color="#37474F")
            # Annotate at the right edge so the labels never cover the data.
            axes.annotate(label, xy=(1.0, value), xycoords=("axes fraction", "data"),
                          xytext=(-6, 4), textcoords="offset points",
                          ha="right", fontsize=9, color="#37474F")
        axes.axhline(0.0, linewidth=0.8, color="#B0BEC5", zorder=0)
        axes.set_xlabel("Mean of encoder and camera angle (°)")
        axes.set_ylabel("Camera − encoder (°)")
        axes.set_title(title or f"Bland–Altman agreement (n = {len(enc)})")
        axes.grid(alpha=0.25)
        figure.tight_layout()

        path = Path(output_path)
        path.parent.mkdir(parents=True, exist_ok=True)
        figure.savefig(path, dpi=dpi)
        plt.close(figure)
        return path
