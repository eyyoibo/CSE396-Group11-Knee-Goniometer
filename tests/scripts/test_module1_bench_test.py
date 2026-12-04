"""Tests for the parsing and grading helpers of scripts/module1_bench_test.py."""

import importlib.util
from pathlib import Path

_spec = importlib.util.spec_from_file_location(
    "module1_bench_test",
    Path(__file__).resolve().parents[2] / "scripts" / "module1_bench_test.py",
)
bt = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(bt)

LINE = ("\x1b[0;32mI (12345) GONIO: LEFT  count=  1234 angle=  22.21 deg | "
        "RIGHT count=   -56 angle=  -1.01 deg | dropped=3\x1b[0m")


def test_parse_line_with_log_prefix_and_colours():
    s = bt.parse_line(LINE, t=1.5)
    assert (s.left, s.right, s.dropped) == (1234, -56, 3)
    assert s.left_deg == 22.21 and s.right_deg == -1.01 and s.t == 1.5


def test_parse_other_lines_is_none():
    assert bt.parse_line("I (10) GONIO: Waiting for a Bluetooth host") is None


def test_still():
    assert bt.grade_still([100, 101, 100, 102])[0] == "PASS"
    assert bt.grade_still([100, 108])[0] == "FAIL"  # fewer than 3 values
    assert bt.grade_still([100, 105, 100])[0] == "WARN"
    assert bt.grade_still([0, 50, 0])[0] == "FAIL"


def test_direction():
    assert bt.grade_direction(5000, -9000)[0] == "PASS"
    assert bt.grade_direction(5000, 4000)[0] == "FAIL"   # same sign
    assert bt.grade_direction(100, -9000)[0] == "FAIL"   # too small


def test_full_turn():
    assert bt.grade_full_turn(20050)[0] == "PASS"
    assert bt.grade_full_turn(-19900)[0] == "PASS"
    assert bt.grade_full_turn(19500)[0] == "WARN"
    g, d = bt.grade_full_turn(10000)
    assert g == "FAIL" and "half" in d


def test_return_and_quiet():
    assert bt.grade_return(-8)[0] == "PASS"
    assert bt.grade_return(30)[0] == "WARN"
    assert bt.grade_return(200)[0] == "FAIL"
    assert bt.grade_quiet(0, "x")[0] == "PASS"
    assert bt.grade_quiet(25, "x")[0] == "FAIL"


def test_link_rate():
    assert bt.grade_link(49.0, 50.0, "packets/s")[0] == "PASS"
    assert bt.grade_link(5.1, 5.0, "lines/s")[0] == "PASS"
    assert bt.grade_link(20.0, 50.0, "packets/s")[0] == "FAIL"


def test_bluetooth_loss_and_crc():
    (lost_row, crc_row) = bt.grade_loss(received=995, lost=5, crc_errors=0)
    assert lost_row[1] == "PASS" and crc_row[1] == "PASS"
    assert bt.grade_loss(900, 100, 2)[0][1] == "FAIL"
    assert bt.grade_loss(970, 30, 2)[1][1] == "WARN"
