"""
The Python modules of the working tree must reproduce the golden data exactly.

Modules that already call libkg (shared/libkg.py) are compared this way with the
original Python code the data was written from; it covers cases the unit tests do
not, such as damaged streams in random chunks.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import importlib.util
from pathlib import Path

import pytest

GOLDEN_DIR = Path(__file__).resolve().parents[1] / "golden"
_spec = importlib.util.spec_from_file_location("golden_generate", GOLDEN_DIR / "generate.py")
generate = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(generate)


@pytest.mark.parametrize("name", generate.FILES)
def test_working_tree_matches_the_reference(name):
    lines = (GOLDEN_DIR / name).read_text(encoding="utf-8").splitlines()
    expected = [line for line in lines if not line.startswith("#")]
    assert generate.FILES[name]() == expected
