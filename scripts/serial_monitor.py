"""
Serial Monitor — Module 1 Console Without PlatformIO

Prints the ESP32's USB serial log (the ``debug_print_task`` output: raw counts
and angles at 5 Hz) so Module 1 can be demonstrated on any PC with Python and
pyserial, even where PlatformIO is not installed. ``pio device monitor`` stays
the primary tool; this is the fallback used by ``run\\module1_monitor.bat``.

Usage:
    python scripts/serial_monitor.py --list            # show the serial ports
    python scripts/serial_monitor.py                   # auto-pick a port
    python scripts/serial_monitor.py --port COM5
    python scripts/serial_monitor.py --port COM5 --send S

The ``--send`` option writes one command (Z / S / P, or a settings line such
as R50 - see shared/device_commands.py) before monitoring, which is enough to
exercise the firmware's command handler from a terminal.

Stop with Ctrl+C.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import sys
import time
from typing import List, Optional, Tuple

# The repository root is on sys.path when run as "python scripts/serial_monitor.py"
# from the root, which is how the .bat launchers call it.
sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parents[1]))

from shared import device_commands  # noqa: E402  (after the sys.path fix above)

DEFAULT_BAUD = 115200
# Serial port descriptions that usually mean "ESP32 dev board": the CP2102 /
# CH340 / FTDI USB-UART bridges the DevKitC boards are built with.
ESP32_HINTS = ("CP210", "CH340", "CH910", "FTDI", "FT232", "USB-SERIAL", "USB Serial")


def list_ports() -> List[Tuple[str, str]]:
    """Returns ``[(device, description)]`` for every serial port on this PC."""
    try:
        from serial.tools import list_ports as tools
    except ImportError:
        print("pyserial is not installed. Run: pip install pyserial", file=sys.stderr)
        return []
    return [(p.device, p.description or "") for p in tools.comports()]


def pick_port(ports: List[Tuple[str, str]]) -> Optional[str]:
    """
    Chooses a port automatically.

    Prefers one whose description names a USB-UART bridge typical of an ESP32
    board; falls back to the only port present. Returns None when the choice
    would be a guess between several ports.
    """
    for device, description in ports:
        if any(hint.lower() in description.lower() for hint in ESP32_HINTS):
            return device
    if len(ports) == 1:
        return ports[0][0]
    return None


def monitor(port: str, baud: int, send: Optional[str]) -> int:
    """
    Opens the port and prints every line until Ctrl+C.

    Args:
        port: Serial device, e.g. ``COM5`` or ``/dev/ttyUSB0``.
        baud: Bit rate; must match ``monitor_speed`` in platformio.ini.
        send: Optional command written once after opening.

    Returns:
        Process exit code: 0 on a clean Ctrl+C, 1 if the port failed to open.
    """
    try:
        import serial
    except ImportError:
        print("pyserial is not installed. Run: pip install pyserial", file=sys.stderr)
        return 1

    try:
        link = serial.Serial(port, baud, timeout=0.2)
    except Exception as exc:  # SerialException / OSError / PermissionError
        print(f"Could not open {port}: {exc}", file=sys.stderr)
        print("Is another monitor, the Arduino IDE or the Module 2 app using it?",
              file=sys.stderr)
        return 1

    print(f"Listening on {port} at {baud} baud. Ctrl+C to stop.")
    if send:
        command = send.strip()
        if device_commands.parse(command) is None:
            print(f"Refusing to send {command!r}: not a known command "
                  f"(Z / S / P, or R / F / G / D / C with a value).", file=sys.stderr)
        else:
            text = command
            if text not in device_commands.SINGLE_BYTE_COMMANDS:
                text += device_commands.TERMINATOR
            link.write(text.encode("ascii"))
            print(f"Sent: {device_commands.describe(command)}")

    buffer = bytearray()
    try:
        while True:
            chunk = link.read(link.in_waiting or 1)
            if not chunk:
                continue
            buffer.extend(chunk)
            # The firmware logs whole lines; split on newline so a partially
            # received line is not printed twice.
            while b"\n" in buffer:
                raw, _, rest = buffer.partition(b"\n")
                buffer = bytearray(rest)
                line = raw.decode("utf-8", "replace").rstrip("\r")
                print(f"[{time.strftime('%H:%M:%S')}] {line}")
    except KeyboardInterrupt:
        print("\nStopped.")
        return 0
    finally:
        link.close()


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Module 1 serial console (PlatformIO-free fallback)")
    parser.add_argument("--port", help="serial port, e.g. COM5 (default: auto-detect)")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD,
                        help=f"bit rate (default {DEFAULT_BAUD}, matches platformio.ini)")
    parser.add_argument("--list", action="store_true", help="list the serial ports and exit")
    parser.add_argument("--send", help="command to send once after opening (e.g. S, Z, R50)")
    args = parser.parse_args(argv)

    ports = list_ports()
    if args.list:
        if not ports:
            print("No serial ports found.")
            return 1
        print("Serial ports:")
        for device, description in ports:
            print(f"  {device:<10} {description}")
        return 0

    port = args.port
    if not port:
        if not ports:
            print("No serial ports found. Is the ESP32 plugged in over USB?", file=sys.stderr)
            return 1
        port = pick_port(ports)
        if port is None:
            print("Several serial ports found; pick one with --port:", file=sys.stderr)
            for device, description in ports:
                print(f"  {device:<10} {description}", file=sys.stderr)
            return 1
        print(f"Auto-selected {port}.")
    return monitor(port, args.baud, args.send)


if __name__ == "__main__":
    sys.exit(main())
