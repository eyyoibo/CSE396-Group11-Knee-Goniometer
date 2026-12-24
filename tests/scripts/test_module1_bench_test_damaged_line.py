"""A damaged console line must not stop the reader of scripts/module1_bench_test.py."""

import pytest

from scripts.module1_bench_test import parse_line

LINE = "LEFT  count=1 angle={} deg | RIGHT count=2 angle={} deg | dropped=0"


@pytest.mark.parametrize("left, right", [("0.0.2", "0.04"), ("0.02", "."), ("..", "1.0")])
def test_damaged_angle_is_no_sample(left, right):
    assert parse_line(LINE.format(left, right)) is None


def test_intact_line_is_a_sample():
    assert parse_line(LINE.format("0.02", "0.04")).right_deg == 0.04
