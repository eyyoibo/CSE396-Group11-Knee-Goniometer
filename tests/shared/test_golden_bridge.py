"""
The Python modules of the working tree must reproduce the golden data exactly.

Modules that already call libkg (shared/libkg.py) are compared this way with the
original Python code the data was written from; it covers cases the unit tests do
not, such as damaged streams in random chunks. Integers and text must be equal.
Decimal numbers must be too, except in the files whose results went through sin(),
exp() and the like: there the last digits depend on the platform's C library.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import importlib.util
import math
from pathlib import Path

import pytest

GOLDEN_DIR = Path(__file__).resolve().parents[1] / "golden"
_spec = importlib.util.spec_from_file_location("golden_generate", GOLDEN_DIR / "generate.py")
generate = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(generate)


EXACT = ("packets.txt", "stream.txt", "commands.txt", "one_euro.txt", "session_csv.txt",
         "bench.txt")
TOLERANCE = 1e-9


def same_field(actual: str, expected: str) -> bool:
    if actual == expected:
        return True
    if not any(c in expected for c in ".e"):  # an integer, text or nan
        return False
    try:
        return math.isclose(float(actual), float(expected), rel_tol=0.0, abs_tol=TOLERANCE)
    except ValueError:
        return False


@pytest.mark.parametrize("name", generate.FILES)
def test_working_tree_matches_the_reference(name):
    lines = (GOLDEN_DIR / name).read_text(encoding="utf-8").splitlines()
    expected = [line for line in lines if not line.startswith("#")]
    actual = generate.FILES[name]()
    if name in EXACT:
        assert actual == expected
        return
    assert len(actual) == len(expected)
    for number, (a, e) in enumerate(zip(actual, expected), start=1):
        fields, wanted = a.split(), e.split()
        assert len(fields) == len(wanted), f"record {number}: {a!r} != {e!r}"
        assert all(map(same_field, fields, wanted)), f"record {number}: {a!r} != {e!r}"
