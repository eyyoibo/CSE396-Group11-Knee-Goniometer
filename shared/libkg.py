"""
libkg Loader - Temporary Bridge from the Python Modules to the C Library

While the project moves from Python to C, a ported Python module keeps its
interface and calls libkg (``core/``) inside, so the existing Python tests check
the C code. This file finds and loads the shared library; it disappears
together with the Python code.

The library is built with CMake (see the root ``CMakeLists.txt``)::

    run\\build_native.bat                                      (Windows)
    cmake --preset linux && cmake --build --preset linux       (Linux)

The newest ``build/<preset>/bin/libkg`` is used; the environment variable
``KG_LIBKG`` (path of the library) overrides that.

Usage::

    from shared import libkg

    _crc16 = libkg.function("compute_crc16", c_uint16, c_char_p, c_size_t)

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
import os
import sys
from functools import lru_cache
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[1]
BUILD_HINT = ("Build it with run\\build_native.bat (Windows) or "
              "'cmake --preset linux && cmake --build --preset linux'.")

# Return codes, kg_status_t in core/include/kg/status.h
KG_OK = 0
KG_ERR_RANGE = -5


class LibkgError(ImportError):
    """libkg is missing, or older than the Python code that uses it."""


def library_path() -> Path:
    """Path of the library to load; raises LibkgError if it was never built."""
    override = os.environ.get("KG_LIBKG")
    if override:
        return Path(override)
    suffix = {"win32": ".dll", "darwin": ".dylib"}.get(sys.platform, ".so")
    built = sorted(REPO_ROOT.glob(f"build/*/bin/libkg{suffix}"),
                   key=lambda path: path.stat().st_mtime)
    if not built:
        raise LibkgError(f"libkg{suffix} not found under {REPO_ROOT / 'build'}. {BUILD_HINT}")
    return built[-1]


@lru_cache(maxsize=None)
def load() -> ctypes.CDLL:
    """Loads the library once per process."""
    path = library_path()
    try:
        return ctypes.CDLL(str(path))
    except OSError as exc:
        raise LibkgError(f"Could not load {path}: {exc}. {BUILD_HINT}") from exc


def function(name: str, restype: Any, *argtypes: Any) -> Any:
    """The C function ``name`` with its return and argument types declared."""
    try:
        func = getattr(load(), name)
    except AttributeError as exc:
        raise LibkgError(f"{library_path()} has no {name}(): it is out of date. "
                         f"{BUILD_HINT}") from exc
    func.restype = restype
    func.argtypes = argtypes
    return func


def to_int32(value: int) -> int:
    """Limits a Python int to 32 bits, so ctypes cannot wrap it into the valid range."""
    return max(-2**31, min(2**31 - 1, value))
