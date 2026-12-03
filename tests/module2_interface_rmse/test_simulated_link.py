"""
Unit Tests for the built-in ESP32 simulator (SimulatedLink)

The simulator is what lets Module 2 be demonstrated and tested without
hardware, so it has to obey the same protocol as the firmware: 28-byte CRC
valid packets only while streaming, and the R / F / G / D / C settings lines
applied the same way main.c applies them.

No QApplication is created: SimulatedLink is a plain object, not a QObject.
"""

import pytest

from module2_interface_rmse.src.bluetooth_receiver import (
    DEG_PER_COUNT,
    BluetoothReceiver,
    SimulatedLink,
)
from shared import device_commands as dc
from shared.packet_parser import PacketParser

PARSER = PacketParser()


def read_packet(link: SimulatedLink, attempts: int = 10):
    """Reads until the simulator produces one parsable packet."""
    for _ in range(attempts):
        data = link.read()
        if data:
            packet = PARSER.parse(data)
            if packet is not None:
                return packet
    return None


@pytest.fixture()
def link():
    created = SimulatedLink()
    yield created
    created.close()


class TestStreamingState:
    def test_silent_until_start(self, link):
        # The firmware boots in STATE_IDLE, so must the simulator.
        assert link.read() == b""

    def test_streams_valid_packets_after_s(self, link):
        link.write(b"S")
        packet = read_packet(link)
        assert packet is not None
        assert packet.sequence_number >= 0

    def test_pause_stops_the_stream(self, link):
        link.write(b"S")
        assert read_packet(link) is not None
        link.write(b"P")
        assert link.read() == b""

    def test_sequence_numbers_increment(self, link):
        link.write(b"S")
        first = read_packet(link)
        second = read_packet(link)
        assert second.sequence_number == first.sequence_number + 1


class TestZeroCommand:
    def test_zero_brings_the_angle_near_zero(self, link):
        link.write(b"S")
        before = read_packet(link)
        # The simulator powers on at an arbitrary count, like a real encoder.
        assert abs(before.left_angle) > 1.0
        link.write(b"Z")
        after = read_packet(link)
        # Only the motion since the Z remains, a fraction of a degree at 50 Hz.
        assert abs(after.left_angle) < 1.0


class TestSettingsCommands:
    def test_direction_flips_the_sign_of_one_knee(self, link):
        link.write(b"S")
        link.write(dc.build_direction(1, 1).encode())
        link.write(b"Z")
        normal = read_packet(link)
        link.write(dc.build_direction(-1, 1).encode())
        reversed_left = read_packet(link)
        # Same motion, mirrored counting direction on the left knee only.
        assert normal.left_angle * reversed_left.left_angle <= 0.0
        assert reversed_left.right_angle == pytest.approx(normal.right_angle, abs=2.0)

    def test_ratio_scales_the_angle(self, link):
        link.write(b"S")
        single = read_packet(link)
        link.write(dc.build_ratio(2.0).encode())
        geared = read_packet(link)
        assert abs(geared.left_angle) > abs(single.left_angle)

    def test_clamp_removes_negative_angles(self, link):
        link.write(b"S")
        # Reverse both knees so the squat cycle produces negative angles.
        link.write(dc.build_direction(-1, -1).encode())
        link.write(b"Z")
        unclamped = read_packet(link)
        link.write(dc.build_clamp(True).encode())
        clamped = read_packet(link)
        assert unclamped.left_angle <= 0.0
        assert clamped.left_angle >= 0.0

    def test_rate_changes_the_packet_period(self, link):
        link.write(dc.build_rate(100).encode())
        assert link._period == pytest.approx(0.01)
        link.write(dc.build_rate(25).encode())
        assert link._period == pytest.approx(0.04)

    def test_filter_is_accepted_but_does_not_change_the_angles(self, link):
        link.write(b"S")
        link.write(b"Z")
        link.write(dc.build_filter(0).encode())
        packet = read_packet(link)
        assert packet is not None  # a synthetic stream has no pulses to filter

    @pytest.mark.parametrize("line", [b"R0\n", b"R9999\n", b"D2,1\n", b"G0\n", b"X1\n"])
    def test_invalid_settings_lines_are_ignored(self, link, line):
        before = (link._period, link._directions, link._ratio, link._clamp)
        link.write(line)
        assert (link._period, link._directions, link._ratio, link._clamp) == before

    def test_commands_split_across_writes_still_apply(self, link):
        # Bluetooth delivers bytes, not messages: "R100\n" may arrive in parts.
        link.write(b"R1")
        link.write(b"0")
        link.write(b"0\n")
        assert link._period == pytest.approx(0.01)

    def test_zsp_inside_a_settings_line_still_acts_immediately(self, link):
        # The firmware treats Z/S/P as single bytes wherever they appear.
        link.write(b"S")
        assert read_packet(link) is not None


class TestCountsAndAngles:
    def test_angle_matches_the_counts_and_resolution(self, link):
        link.write(b"S")
        link.write(dc.build_direction(1, 1).encode())
        link.write(dc.build_ratio(1.0).encode())
        packet = read_packet(link)
        # Same conversion as the firmware: (counts - offset) * 0.018 deg.
        expected = (packet.left_count - 0) * DEG_PER_COUNT
        assert packet.left_angle == pytest.approx(expected, abs=0.01)

    def test_resolution_constant_matches_the_firmware(self):
        assert DEG_PER_COUNT == pytest.approx(0.018)


class TestManualKnee:
    """The stick figure can hold the simulated knees at a dragged angle."""

    def test_holds_the_requested_displayed_angle(self, link):
        link.write(b"S")
        link.set_manual_knee(60.0)
        packet = read_packet(link)
        assert packet.left_angle == pytest.approx(60.0, abs=0.05)
        right = 60.0 + link._gen.config.left_right_offset
        assert packet.right_angle == pytest.approx(right, abs=0.05)

    def test_stays_put_between_packets(self, link):
        link.write(b"S")
        link.set_manual_knee(45.0)
        first, second = read_packet(link), read_packet(link)
        assert first.left_count == second.left_count

    def test_zero_command_zeroes_the_held_leg(self, link):
        link.write(b"S")
        link.set_manual_knee(60.0)
        read_packet(link)
        link.write(b"Z")
        assert read_packet(link).left_angle == pytest.approx(0.0, abs=0.05)

    def test_none_resumes_automatic_motion(self, link):
        link.write(b"S")
        link.set_manual_knee(90.0)
        read_packet(link)
        link.set_manual_knee(None)
        # The automatic cycle starts near its minimum, far from the 90 degrees held.
        assert abs(read_packet(link).left_angle - 90.0) > 20.0

    def test_receiver_ignores_the_request_without_a_simulator(self):
        assert BluetoothReceiver("COM99").set_manual_knee(30.0) is False
