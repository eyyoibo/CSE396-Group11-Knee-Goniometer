"""Unit tests for the 2D simulation renderer."""

import numpy as np

from module3_mediapipe_simulation.src.simulation_renderer import (
    SimulationRenderer,
)


class TestSimulationRenderer:
    """Test suite for SimulationRenderer."""

    def setup_method(self):
        """Initialize renderer instance before each test."""
        self.renderer = SimulationRenderer()

    def test_draw_angle_arc_changes_frame(self):
        """Verify drawing an arc changes pixels and preserves frame shape."""
        frame = np.zeros((200, 200, 3), dtype=np.uint8)

        result = self.renderer.draw_angle_arc(
            frame,
            hip_point=(60, 100),
            knee_point=(100, 100),
            ankle_point=(100, 140),
            angle=45.0,
        )

        assert result.shape == frame.shape
        assert np.any(result != 0)

    def test_draw_angle_arc_handles_zero_length_limb(self):
        """Verify degenerate limb coordinates do not raise or alter the frame."""
        frame = np.zeros((200, 200, 3), dtype=np.uint8)

        result = self.renderer.draw_angle_arc(
            frame,
            hip_point=(100, 100),
            knee_point=(100, 100),
            ankle_point=(100, 140),
            angle=45.0,
        )

        assert result.shape == frame.shape
        assert not np.any(result)

    def test_draw_angle_arc_handles_zero_angle(self):
        """Verify zero flexion does not attempt to draw a visible arc."""
        frame = np.zeros((200, 200, 3), dtype=np.uint8)

        result = self.renderer.draw_angle_arc(
            frame,
            hip_point=(60, 100),
            knee_point=(100, 100),
            ankle_point=(100, 140),
            angle=0.0,
        )

        assert result.shape == frame.shape
        assert not np.any(result)
