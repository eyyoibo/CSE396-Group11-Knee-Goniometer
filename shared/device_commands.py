"""
Device Command Codec — Host to Firmware Control Protocol

Builds and parses the ASCII control commands the hosts (Module 2 desktop app,
Module 4 mobile app) send to the ESP32 over Bluetooth SPP.

Two command families share the same byte stream:

* **Single-byte commands** ``Z`` / ``S`` / ``P`` (zero, start, pause). They act
  the moment the firmware receives the byte, exactly as before this module
  existed, so an old host keeps working.
* **Line commands**, one ASCII letter plus a value, terminated by ``\\n``.
  They change the encoder settings that used to be compile-time ``#define``
  values in ``module1_hardware_encoder/include/config.h``:

  =========  ==============  ====================================================
  Syntax     Example         Meaning
  =========  ==============  ====================================================
  ``R<hz>``  ``R50``         Telemetry stream rate in Hz (``TX_FREQ_HZ``)
  ``F<ns>``  ``F1000``       PCNT glitch filter width in ns, 0 = off
  ``G<f>``   ``G2.0``        Knee angle per encoder shaft angle (brace ratio)
  ``D<l,r>`` ``D1,-1``       Counting direction of each encoder, +1 or -1
  ``C<0|1>`` ``C1``          Clamp the transmitted angle to [0, 180] degrees
  =========  ==============  ====================================================

The firmware applies a line command to its live state; nothing is written to
flash, so a power cycle returns to the ``config.h`` defaults.

Side-effect free, so both the GUI and the built-in ESP32 simulator use it and
the unit tests cover it without hardware. The work is done by libkg
(core/src/commands.c); this module only converts between Python and C types.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
from typing import Any, Optional, Tuple

from shared import libkg

# ----------------------------------------------------------------------
# Single-byte commands (unchanged legacy protocol)
# ----------------------------------------------------------------------
CMD_ZERO = "Z"
CMD_START = "S"
CMD_PAUSE = "P"
SINGLE_BYTE_COMMANDS = (CMD_ZERO, CMD_START, CMD_PAUSE)

# ----------------------------------------------------------------------
# Line command letters and the limits the firmware also enforces
# ----------------------------------------------------------------------
CMD_RATE = "R"
CMD_FILTER = "F"
CMD_RATIO = "G"
CMD_DIRECTION = "D"
CMD_CLAMP = "C"
LINE_COMMANDS = (CMD_RATE, CMD_FILTER, CMD_RATIO, CMD_DIRECTION, CMD_CLAMP)

TERMINATOR = "\n"

RATE_MIN_HZ = 1
RATE_MAX_HZ = 200

# The ESP32 PCNT glitch filter counts APB clock cycles (80 MHz) in a 10-bit
# field, so ~12.7 us is the hardware ceiling; 10 us keeps a safety margin.
FILTER_MIN_NS = 0
FILTER_MAX_NS = 10_000

RATIO_MIN = 0.1
RATIO_MAX = 10.0

VALID_DIRECTIONS = (-1, 1)


class CommandError(ValueError):
    """A command value is outside the range the firmware accepts."""


class _Command(ctypes.Structure):
    """kg_command_t"""
    _fields_ = [("letter", ctypes.c_char), ("value", ctypes.c_int32), ("left", ctypes.c_int32),
                ("right", ctypes.c_int32), ("ratio", ctypes.c_double)]


_BUFFER_SIZE = 32  # KG_COMMAND_MAX
_build_rate = libkg.function("kg_command_build_rate", ctypes.c_int, ctypes.c_int32,
                             ctypes.c_char_p, ctypes.c_size_t)
_build_filter = libkg.function("kg_command_build_filter", ctypes.c_int, ctypes.c_int32,
                               ctypes.c_char_p, ctypes.c_size_t)
_build_ratio = libkg.function("kg_command_build_ratio", ctypes.c_int, ctypes.c_double,
                              ctypes.c_char_p, ctypes.c_size_t)
_build_direction = libkg.function("kg_command_build_direction", ctypes.c_int, ctypes.c_int32,
                                  ctypes.c_int32, ctypes.c_char_p, ctypes.c_size_t)
_build_clamp = libkg.function("kg_command_build_clamp", ctypes.c_int, ctypes.c_bool,
                              ctypes.c_char_p, ctypes.c_size_t)
_parse = libkg.function("kg_command_parse", ctypes.c_int, ctypes.c_char_p,
                        ctypes.POINTER(_Command))
_describe = libkg.function("kg_command_describe", ctypes.c_int, ctypes.c_char_p,
                           ctypes.c_char_p, ctypes.c_size_t)


def _build(builder: Any, *values: Any, error: str) -> str:
    """Runs one C builder; a value it refuses raises CommandError(error)."""
    out = ctypes.create_string_buffer(_BUFFER_SIZE)
    if builder(*values, out, _BUFFER_SIZE) != libkg.KG_OK:
        raise CommandError(error)
    return out.value.decode("ascii")


def _range_error(name: str, value: Any, low: Any, high: Any) -> str:
    return f"{name} must be between {low} and {high}, got {value}"


def build_rate(hz: int) -> str:
    """
    Telemetry stream rate command.

    Args:
        hz: Packets per second, 1-200. The firmware rounds the period to whole
            FreeRTOS ticks (1 ms), so 50 Hz -> 20 ms exactly.

    Raises:
        CommandError: ``hz`` is out of range.
    """
    hz = int(hz)
    return _build(_build_rate, libkg.to_int32(hz),
                  error=_range_error("rate", hz, RATE_MIN_HZ, RATE_MAX_HZ))


def build_filter(nanoseconds: int) -> str:
    """
    PCNT glitch filter command (the "pulse duration" rejected as noise).

    Args:
        nanoseconds: Pulses shorter than this are ignored by the hardware
            counter; 0 disables the filter. 1000 ns is the project default.

    Raises:
        CommandError: ``nanoseconds`` is out of range.
    """
    ns = int(nanoseconds)
    return _build(_build_filter, libkg.to_int32(ns),
                  error=_range_error("filter", ns, FILTER_MIN_NS, FILTER_MAX_NS))


def build_ratio(knee_per_encoder: float) -> str:
    """
    Brace transmission ratio command (knee angle per encoder shaft angle):
    1.0 for a single-axis hinge, 2.0 for a geared two-joint brace.

    Raises:
        CommandError: the ratio is out of range.
    """
    ratio = float(knee_per_encoder)
    return _build(_build_ratio, ratio, error=_range_error("ratio", ratio, RATIO_MIN, RATIO_MAX))


def build_direction(left: int, right: int) -> str:
    """
    Counting direction command for the two mirror-mounted encoders.

    Args:
        left: +1 or -1 for the left knee.
        right: +1 or -1 for the right knee.

    Raises:
        CommandError: a value is not +1 or -1.
    """
    left, right = int(left), int(right)
    name, value = (("left", left) if left not in VALID_DIRECTIONS else ("right", right))
    return _build(_build_direction, libkg.to_int32(left), libkg.to_int32(right),
                  error=f"{name} direction must be +1 or -1, got {value}")


def build_clamp(enabled: bool) -> str:
    """Angle clamping command: True limits the angle to [0, 180] degrees."""
    return _build(_build_clamp, bool(enabled), error="clamp command failed")


def parse(line: str) -> Optional[Tuple[str, Any]]:
    """
    Parses one received command line (the firmware's parser in C mirrors this).

    Args:
        line: One command without its terminator, e.g. ``"R50"``. Surrounding
            whitespace is ignored.

    Returns:
        ``(letter, value)`` where value is an ``int`` for R / F, a ``float``
        for G, a ``(left, right)`` tuple for D and a ``bool`` for C; or None
        if the line is empty, unknown or malformed. A single ``Z`` / ``S`` /
        ``P`` is returned as ``(letter, None)``.
    """
    command = _Command()
    if "\0" in line or _parse(line.encode("utf-8"), ctypes.byref(command)) != libkg.KG_OK:
        return None
    letter = command.letter.decode("ascii")
    if letter in SINGLE_BYTE_COMMANDS:
        return letter, None
    if letter == CMD_RATIO:
        return letter, command.ratio
    if letter == CMD_DIRECTION:
        return letter, (command.left, command.right)
    if letter == CMD_CLAMP:
        return letter, command.value == 1
    return letter, command.value


def describe(command: str) -> str:
    """Short human-readable form of a command, for status bars and logs."""
    line = command.encode("utf-8")
    out = ctypes.create_string_buffer(4 * len(line) + 64)  # an escape takes up to 4 bytes
    _describe(line, out, len(out))
    return out.value.decode("utf-8")
