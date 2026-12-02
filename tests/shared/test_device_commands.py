"""
Unit Tests for shared.device_commands

Covers the host side of the firmware control protocol: the builders produce
exactly the bytes the firmware's parser expects, out-of-range values are
refused before they reach the serial link, and parse() is the inverse of the
builders (the firmware's C parser in main.c mirrors the same rules).
"""

import pytest

from shared import device_commands as dc


class TestSingleByteCommands:
    """'Z' / 'S' / 'P' must stay a bare byte with no terminator."""

    @pytest.mark.parametrize("command", dc.SINGLE_BYTE_COMMANDS)
    def test_parsed_without_a_value(self, command):
        assert dc.parse(command) == (command, None)

    def test_the_three_legacy_commands_are_exactly_zsp(self):
        assert dc.SINGLE_BYTE_COMMANDS == ("Z", "S", "P")


class TestRate:
    def test_builds_the_expected_line(self):
        assert dc.build_rate(50) == "R50\n"

    def test_accepts_the_range_boundaries(self):
        assert dc.build_rate(dc.RATE_MIN_HZ) == f"R{dc.RATE_MIN_HZ}\n"
        assert dc.build_rate(dc.RATE_MAX_HZ) == f"R{dc.RATE_MAX_HZ}\n"

    @pytest.mark.parametrize("hz", [0, -10, dc.RATE_MAX_HZ + 1, 10_000])
    def test_rejects_out_of_range(self, hz):
        with pytest.raises(dc.CommandError):
            dc.build_rate(hz)

    def test_round_trips_through_parse(self):
        assert dc.parse("R120") == (dc.CMD_RATE, 120)

    def test_parse_refuses_an_out_of_range_value(self):
        assert dc.parse(f"R{dc.RATE_MAX_HZ + 1}") is None


class TestGlitchFilter:
    def test_builds_the_expected_line(self):
        assert dc.build_filter(1000) == "F1000\n"

    def test_zero_disables_the_filter(self):
        assert dc.build_filter(0) == "F0\n"
        assert dc.parse("F0") == (dc.CMD_FILTER, 0)

    @pytest.mark.parametrize("ns", [-1, dc.FILTER_MAX_NS + 1])
    def test_rejects_out_of_range(self, ns):
        with pytest.raises(dc.CommandError):
            dc.build_filter(ns)

    def test_upper_bound_matches_the_firmware(self):
        # PCNT_GLITCH_FILTER_MAX_NS in module1_hardware_encoder/include/config.h
        # is asserted against this value by the Module 1 C test suite.
        assert dc.FILTER_MAX_NS == 10_000


class TestRatio:
    def test_builds_a_compact_decimal(self):
        assert dc.build_ratio(1.0) == "G1\n"
        assert dc.build_ratio(2.5) == "G2.5\n"

    @pytest.mark.parametrize("ratio", [0.0, 0.05, 10.5, -2.0])
    def test_rejects_out_of_range(self, ratio):
        with pytest.raises(dc.CommandError):
            dc.build_ratio(ratio)

    def test_round_trips_through_parse(self):
        letter, value = dc.parse("G2.0")
        assert letter == dc.CMD_RATIO
        assert value == pytest.approx(2.0)


class TestDirection:
    def test_builds_both_signs(self):
        assert dc.build_direction(1, -1) == "D1,-1\n"
        assert dc.build_direction(-1, 1) == "D-1,1\n"

    @pytest.mark.parametrize("left,right", [(0, 1), (1, 0), (2, 1), (1, -2)])
    def test_rejects_anything_but_plus_or_minus_one(self, left, right):
        with pytest.raises(dc.CommandError):
            dc.build_direction(left, right)

    def test_round_trips_through_parse(self):
        assert dc.parse("D-1,1") == (dc.CMD_DIRECTION, (-1, 1))

    @pytest.mark.parametrize("line", ["D1", "D1;1", "D1,", "D,1", "D2,1"])
    def test_parse_refuses_malformed_pairs(self, line):
        assert dc.parse(line) is None


class TestClamp:
    def test_builds_both_states(self):
        assert dc.build_clamp(True) == "C1\n"
        assert dc.build_clamp(False) == "C0\n"

    def test_round_trips_through_parse(self):
        assert dc.parse("C1") == (dc.CMD_CLAMP, True)
        assert dc.parse("C0") == (dc.CMD_CLAMP, False)

    @pytest.mark.parametrize("line", ["C", "C2", "Cyes"])
    def test_parse_refuses_other_values(self, line):
        assert dc.parse(line) is None


class TestParseRobustness:
    """A corrupted or foreign line must be ignored, never guessed at."""

    @pytest.mark.parametrize("line", ["", "   ", "\n", "X99", "50", "?"])
    def test_unknown_lines_return_none(self, line):
        assert dc.parse(line) is None

    def test_terminator_and_whitespace_are_ignored(self):
        assert dc.parse(" R50 \n") == (dc.CMD_RATE, 50)

    def test_lowercase_letters_are_accepted(self):
        # A terminal or test script may send a lowercase command by hand.
        assert dc.parse("r50") == (dc.CMD_RATE, 50)

    def test_every_builder_output_parses_back(self):
        built = [
            dc.build_rate(50),
            dc.build_filter(1000),
            dc.build_ratio(1.0),
            dc.build_direction(1, -1),
            dc.build_clamp(True),
        ]
        for command in built:
            assert command.endswith(dc.TERMINATOR)
            assert dc.parse(command) is not None


class TestDescribe:
    @pytest.mark.parametrize("command,fragment", [
        ("Z", "zero"),
        ("S", "start"),
        ("P", "pause"),
        ("R50", "50 Hz"),
        ("F1000", "1000 ns"),
        ("F0", "off"),
        ("G2.0", "2x"),
        ("D1,-1", "right -1"),
        ("C1", "on"),
    ])
    def test_human_readable_text(self, command, fragment):
        assert fragment in dc.describe(command)

    def test_unknown_command_is_reported_as_such(self):
        assert "unknown" in dc.describe("X1")
