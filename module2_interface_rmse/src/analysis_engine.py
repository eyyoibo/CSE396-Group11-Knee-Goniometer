"""
Statistical Discrepancy Engine — RMSE, MAE & Bland-Altman Analytics

Computes sliding-window and cumulative statistical discrepancy metrics
between rotary encoder angular telemetry and optical pose estimation series,
and exports the publication-quality Bland-Altman figure (issue_09).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

from pathlib import Path
from typing import Dict, Optional, Union

import numpy as np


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
        if len(encoder_values) == 0 or len(camera_values) == 0:
            return 0.0
        encoder_window = encoder_values[-self.window_size:]
        camera_window = camera_values[-self.window_size:]
        valid_mask = np.isfinite(encoder_window) & np.isfinite(camera_window)
        if not np.any(valid_mask):
            return 0.0
        diff = camera_window[valid_mask] - encoder_window[valid_mask]
        return float(np.sqrt(np.mean(diff ** 2)))

    def compute_sliding_mae(self, encoder_values: np.ndarray,
                            camera_values: np.ndarray) -> float:
        """
        Calculates Mean Absolute Error (MAE) across the trailing window:
            MAE = (1/n) * sum(|theta_cam_i - theta_enc_i|)
        """
        if len(encoder_values) == 0 or len(camera_values) == 0:
            return 0.0
        encoder_window = encoder_values[-self.window_size:]
        camera_window = camera_values[-self.window_size:]
        valid_mask = np.isfinite(encoder_window) & np.isfinite(camera_window)
        if not np.any(valid_mask):
            return 0.0
        diff = np.abs(camera_window[valid_mask] - encoder_window[valid_mask])
        return float(np.mean(diff))

    def compute_bland_altman(self, encoder_series: np.ndarray,
                             camera_series: np.ndarray) -> Dict[str, float]:
        """
        Computes Bland-Altman method comparison parameters:
        - Mean difference (systematic bias, d_bar)
        - Standard deviation of differences (SD)
        - Upper 95% limit of agreement (d_bar + 1.96 * SD)
        - Lower 95% limit of agreement (d_bar - 1.96 * SD)
        """
        valid_mask = np.isfinite(camera_series) & np.isfinite(encoder_series)
        enc_valid = encoder_series[valid_mask]
        cam_valid = camera_series[valid_mask]

        if len(enc_valid) == 0:
            return {"bias": 0.0, "sd": 0.0, "upper_loa": 0.0, "lower_loa": 0.0}

        differences = cam_valid - enc_valid
        bias = float(np.mean(differences))
        sd = float(np.std(differences, ddof=1)) if len(differences) > 1 else 0.0

        return {
            "bias": bias,
            "sd": sd,
            "upper_loa": bias + 1.96 * sd,
            "lower_loa": bias - 1.96 * sd
        }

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
        nan = float("nan")
        encoder_series = np.asarray(encoder_series, dtype=float)
        camera_series = np.asarray(camera_series, dtype=float)
        if encoder_series.size == 0 or encoder_series.size != camera_series.size:
            return {"peak_flexion": nan, "discrepancy": nan, "abs_discrepancy": nan}

        valid = np.isfinite(encoder_series) & np.isfinite(camera_series)
        if not np.any(valid):
            return {"peak_flexion": nan, "discrepancy": nan, "abs_discrepancy": nan}

        enc_valid = encoder_series[valid]
        cam_valid = camera_series[valid]
        index = int(np.argmax(enc_valid))
        difference = float(cam_valid[index] - enc_valid[index])
        return {
            "peak_flexion": float(enc_valid[index]),
            "discrepancy": difference,
            "abs_discrepancy": abs(difference),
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
