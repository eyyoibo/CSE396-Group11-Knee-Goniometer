"""
Simulation Renderer Module — 2D Kinematic Skeleton & HUD Overlay

Renders real-time 2D schematic bone segments, joint highlights,
angular flexion arcs, and transparent HUD panels onto video frames.

This rendering is a 2D geometric visualization of measured kinematic angles,
not an anatomical 3D simulation or clinical diagnostic model.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
from typing import Dict, Tuple
import cv2
import numpy as np


class SimulationRenderer:
    """
    Renders 2D schematic kinematic lower-limb visualization and HUD overlay.
    """

    COLOR_BONE = (0, 255, 128)        # Green: bone segments
    COLOR_JOINT = (0, 165, 255)       # Orange: joint centers
    COLOR_ARC = (255, 255, 0)         # Cyan: angular arc
    COLOR_TEXT = (255, 255, 255)      # White: HUD text
    COLOR_PANEL_BG = (40, 40, 40)     # Dark Gray: HUD panel background

    def __init__(
        self,
        bone_thickness: int = 3,
        joint_radius: int = 6,
        panel_alpha: float = 0.7,
    ) -> None:
        self.bone_thickness = bone_thickness
        self.joint_radius = joint_radius
        self.panel_alpha = panel_alpha

    def draw_skeleton_overlay(
        self,
        frame: np.ndarray,
        landmarks: Dict[str, Tuple[int, int]],
    ) -> np.ndarray:
        """
        Draws line segments connecting Hip -> Knee and Knee -> Ankle.
        """
        if "hip" in landmarks and "knee" in landmarks:
            cv2.line(
                frame,
                landmarks["hip"],
                landmarks["knee"],
                self.COLOR_BONE,
                self.bone_thickness,
            )
        if "knee" in landmarks and "ankle" in landmarks:
            cv2.line(
                frame,
                landmarks["knee"],
                landmarks["ankle"],
                self.COLOR_BONE,
                self.bone_thickness,
            )

        for pt in landmarks.values():
            cv2.circle(frame, pt, self.joint_radius, self.COLOR_JOINT, -1)

        return frame

    def draw_angle_arc(
        self,
        frame: np.ndarray,
        hip_point: Tuple[int, int],
        knee_point: Tuple[int, int],
        ankle_point: Tuple[int, int],
        angle: float,
    ) -> np.ndarray:
        """
        Draws a knee-centered arc oriented between the hip and ankle segments.

        The sweep represents measured flexion; the radius scales with shank length.
        """
        points = (hip_point, knee_point, ankle_point)
        if not all(
            math.isfinite(coordinate)
            for point in points
            for coordinate in point
        ):
            return frame

        sweep_angle = float(angle)
        if not math.isfinite(sweep_angle) or sweep_angle <= 0:
            return frame

        hip_dx = hip_point[0] - knee_point[0]
        hip_dy = hip_point[1] - knee_point[1]
        ankle_dx = ankle_point[0] - knee_point[0]
        ankle_dy = ankle_point[1] - knee_point[1]
        shank_length = math.hypot(ankle_dx, ankle_dy)
        if math.hypot(hip_dx, hip_dy) == 0 or shank_length == 0:
            return frame

        hip_direction = math.degrees(math.atan2(hip_dy, hip_dx))
        ankle_direction = math.degrees(math.atan2(ankle_dy, ankle_dx))
        direction_difference = (
            ankle_direction - hip_direction + 180
        ) % 360 - 180
        sweep_angle = min(sweep_angle, 180)

        if direction_difference >= 0:
            start_angle = hip_direction
            end_angle = hip_direction + sweep_angle
        else:
            start_angle = hip_direction - sweep_angle
            end_angle = hip_direction

        radius = max(1, round(shank_length * 0.25))
        cv2.ellipse(
            frame,
            knee_point,
            (radius, radius),
            0,
            start_angle,
            end_angle,
            self.COLOR_ARC,
            self.bone_thickness,
        )
        return frame

    def draw_info_panel(
        self,
        frame: np.ndarray,
        angle: float,
        visibility: float,
        fps: float,
    ) -> np.ndarray:
        """
        Overlays a semi-transparent HUD telemetry panel in the upper-right corner.
        """
        h, w, _ = frame.shape
        panel_w, panel_h = 240, 100
        x1, y1 = w - panel_w - 20, 20
        x2, y2 = w - 20, y1 + panel_h

        overlay = frame.copy()
        cv2.rectangle(overlay, (x1, y1), (x2, y2), self.COLOR_PANEL_BG, -1)
        cv2.addWeighted(overlay, self.panel_alpha, frame, 1 - self.panel_alpha, 0, frame)

        cv2.putText(frame, f"Knee Angle: {angle:.1f} deg", (x1 + 12, y1 + 30),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.55, self.COLOR_TEXT, 1)
        cv2.putText(frame, f"Visibility: {visibility:.2f}", (x1 + 12, y1 + 55),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.55, self.COLOR_TEXT, 1)
        cv2.putText(frame, f"Process FPS: {fps:.1f}", (x1 + 12, y1 + 80),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.55, self.COLOR_TEXT, 1)

        return frame
