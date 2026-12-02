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

Pure stdlib and side-effect free, so both the GUI and the built-in ESP32
simulator use it and the unit tests cover it without hardware.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

from typing import Any, Optional, Tuple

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


def _check_range(name: str, value: Any, low: Any, high: Any) -> None:
    if not low <= value <= high:
        raise CommandError(f"{name} must be between {low} and {high}, got {value}")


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
    _check_range("rate", hz, RATE_MIN_HZ, RATE_MAX_HZ)
    return f"{CMD_RATE}{hz}{TERMINATOR}"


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
    _check_range("filter", ns, FILTER_MIN_NS, FILTER_MAX_NS)
    return f"{CMD_FILTER}{ns}{TERMINATOR}"


def build_ratio(knee_per_encoder: float) -> str:
    """
    Brace transmission ratio command (knee angle per encoder shaft angle):
    1.0 for a single-axis hinge, 2.0 for a geared two-joint brace.

    Raises:
        CommandError: the ratio is out of range.
    """
    ratio = float(knee_per_encoder)
    _check_range("ratio", ratio, RATIO_MIN, RATIO_MAX)
    return f"{CMD_RATIO}{ratio:g}{TERMINATOR}"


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
    for name, value in (("left direction", left), ("right direction", right)):
        if value not in VALID_DIRECTIONS:
            raise CommandError(f"{name} must be +1 or -1, got {value}")
    return f"{CMD_DIRECTION}{left},{right}{TERMINATOR}"


def build_clamp(enabled: bool) -> str:
    """Angle clamping command: True limits the angle to [0, 180] degrees."""
    return f"{CMD_CLAMP}{1 if enabled else 0}{TERMINATOR}"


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
    line = line.strip()
    if not line:
        return None
    letter, rest = line[0].upper(), line[1:].strip()
    if letter in SINGLE_BYTE_COMMANDS and not rest:
        return letter, None
    try:
        if letter == CMD_RATE:
            value = int(rest)
            _check_range("rate", value, RATE_MIN_HZ, RATE_MAX_HZ)
            return letter, value
        if letter == CMD_FILTER:
            value = int(rest)
            _check_range("filter", value, FILTER_MIN_NS, FILTER_MAX_NS)
            return letter, value
        if letter == CMD_RATIO:
            ratio = float(rest)
            _check_range("ratio", ratio, RATIO_MIN, RATIO_MAX)
            return letter, ratio
        if letter == CMD_DIRECTION:
            left_text, right_text = rest.split(",", 1)
            left, right = int(left_text), int(right_text)
            if left not in VALID_DIRECTIONS or right not in VALID_DIRECTIONS:
                return None
            return letter, (left, right)
        if letter == CMD_CLAMP:
            if rest not in ("0", "1"):
                return None
            return letter, rest == "1"
    except (CommandError, ValueError):
        return None
    return None


def describe(command: str) -> str:
    """Short human-readable form of a command, for status bars and logs."""
    parsed = parse(command)
    if parsed is None:
        return f"unknown command {command.strip()!r}"
    letter, value = parsed
    # One branch per command: the value types differ (int / float / tuple /
    # bool / None), so they cannot share a single format expression.
    if letter == CMD_ZERO:
        return "zero both knees"
    if letter == CMD_START:
        return "start streaming"
    if letter == CMD_PAUSE:
        return "pause streaming"
    if letter == CMD_RATE:
        return f"stream rate {value} Hz"
    if letter == CMD_FILTER:
        return f"glitch filter {value} ns" if value else "glitch filter off"
    if letter == CMD_RATIO:
        return f"brace ratio {value:g}x"
    if letter == CMD_DIRECTION:
        left, right = value  # type: ignore[misc]
        return f"direction left {left:+d}, right {right:+d}"
    if letter == CMD_CLAMP:
        return f"angle clamping {'on' if value else 'off'}"
    return letter
