"""
Module 1 Bench Test — Guided Encoder Test (USB Console or Bluetooth)

Walks the user through the Module 1 hardware checks with a real ESP32 and
encoders, in a terminal, and grades every step PASS / WARN / FAIL. Two links:

* USB (``--port COM7``): reads the firmware's ``debug_print_task`` console
  lines (both encoders' raw counts, 5 per second). No pairing needed.
* Bluetooth (``--bluetooth COM6``, the paired ESP32's *Outgoing* port):
  sends 'S' (start) and 'Z' (zero), decodes the 28-byte telemetry packets
  (50 Hz) with shared/packet_parser.py and also grades packet rate, lost
  packets (sequence gaps) and CRC errors. Sends 'P' (pause) at the end.

Steps (per tested encoder):
    1. Link        - console lines arrive at ~5 Hz, no reboot
    2. Still       - shaft untouched for 10 s: count stays put (noise check)
    3. Direction   - forward and backward turns count in opposite directions
    4. Full turn   - one marked revolution = 20 000 counts (5000 PPR x 4)
    5. Repeat      - 10 back-and-forth swings, back to the mark: no lost counts
    6. Cable       - wiggle the cable without turning the shaft: no counts
    7. Crosstalk   - turning one encoder does not move the other (both only)

Each step measures the change from the count at its start, so the result
does not depend on where the shafts were at power-up.

Usage (repository root):
    python scripts/module1_bench_test.py --port COM7               # USB console
    python scripts/module1_bench_test.py --bluetooth COM6 --side both
    python scripts/module1_bench_test.py --port COM7 --live         # angles only
    python scripts/module1_bench_test.py --list
    run\\module1_bench_test.bat --bluetooth COM6

Close any other serial monitor on the port first.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import csv
import re
import sys
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from scripts.serial_monitor import list_ports, pick_port  # noqa: E402
from shared.packet_parser import PacketStreamDecoder  # noqa: E402

COUNTS_PER_REV = 20000
DEG_PER_COUNT = 360.0 / COUNTS_PER_REV

_ANSI = re.compile(r"\x1b\[[0-9;]*m")
_LINE = re.compile(
    r"LEFT\s+count=\s*(-?\d+)\s+angle=\s*(-?[\d.]+)\s*deg\s*\|\s*"
    r"RIGHT\s+count=\s*(-?\d+)\s+angle=\s*(-?[\d.]+)\s*deg\s*\|\s*dropped=(\d+)"
)
_BOOT = "Starting Knee Goniometer Firmware"


@dataclass
class Sample:
    t: float
    left: int
    right: int
    left_deg: float
    right_deg: float
    dropped: int


def parse_line(text: str, t: float = 0.0) -> Optional[Sample]:
    """Parses one debug_print_task line; None for any other log line."""
    m = _LINE.search(_ANSI.sub("", text))
    if not m:
        return None
    lc, la, rc, ra, dropped = m.groups()
    try:
        return Sample(t, int(lc), int(rc), float(la), float(ra), int(dropped))
    except ValueError:  # a damaged line, e.g. "0.0.2": must not end the reader thread
        return None


# ---------------------------------------------------------------------------
# Grading (pure functions, unit-tested)
# ---------------------------------------------------------------------------
def grade_still(values: List[int]) -> Tuple[str, str]:
    """Count spread while untouched: <=2 PASS, <=10 WARN, else FAIL."""
    if len(values) < 3:
        return "FAIL", "not enough data"
    spread = max(values) - min(values)
    grade = "PASS" if spread <= 2 else "WARN" if spread <= 10 else "FAIL"
    return grade, f"spread {spread} counts ({spread * DEG_PER_COUNT:.3f} deg)"


def grade_direction(forward: int, backward: int) -> Tuple[str, str]:
    """Both moves must be large (>500 counts) and of opposite sign."""
    detail = f"forward {forward:+d}, backward {backward:+d} counts"
    if abs(forward) < 500 or abs(backward) < 500:
        return "FAIL", detail + " (turn at least a quarter turn each way)"
    if (forward > 0) == (backward > 0):
        return "FAIL", detail + " (same sign: channel A or B missing?)"
    sign = "positive" if forward > 0 else "negative"
    return "PASS", detail + f"; forward counts {sign}"


def grade_full_turn(delta: int) -> Tuple[str, str]:
    """|delta| vs 20 000: within 1 % PASS, 5 % WARN, else FAIL."""
    err = abs(abs(delta) - COUNTS_PER_REV)
    pct = 100.0 * err / COUNTS_PER_REV
    grade = "PASS" if pct <= 1.0 else "WARN" if pct <= 5.0 else "FAIL"
    hint = ""
    if abs(delta) < COUNTS_PER_REV * 0.6 and abs(delta) > COUNTS_PER_REV * 0.4:
        hint = " (about half: one channel may count single edges only)"
    elif abs(delta) < COUNTS_PER_REV * 0.3:
        hint = " (far too low: was the turn complete? channel missing?)"
    return grade, f"{delta:+d} counts, expected +/-{COUNTS_PER_REV} ({pct:.2f} % off){hint}"


def grade_return(delta: int) -> Tuple[str, str]:
    """Back at the mark after swinging: <=10 counts PASS, <=50 WARN."""
    grade = "PASS" if abs(delta) <= 10 else "WARN" if abs(delta) <= 50 else "FAIL"
    return grade, f"{delta:+d} counts from the start ({delta * DEG_PER_COUNT:+.2f} deg)"


def grade_quiet(spread: int, what: str) -> Tuple[str, str]:
    """Counts that must not move: <=2 PASS, <=10 WARN, else FAIL."""
    grade = "PASS" if spread <= 2 else "WARN" if spread <= 10 else "FAIL"
    return grade, f"{what} moved {spread} counts"


# ---------------------------------------------------------------------------
# Serial reader
# ---------------------------------------------------------------------------
def grade_link(rate: float, expected: float, unit: str) -> Tuple[str, str]:
    """Measured rate within +/-30 % of the expected one."""
    grade = "PASS" if 0.7 * expected <= rate <= 1.3 * expected else "FAIL"
    return grade, f"{rate:.1f} {unit} (expected ~{expected:g})"


def grade_loss(received: int, lost: int, crc_errors: int) -> List[Tuple[str, str, str]]:
    """Bluetooth link quality: lost packets (<1 % PASS, <5 % WARN) and CRC errors."""
    total = received + lost
    pct = 100.0 * lost / total if total else 100.0
    g = "PASS" if pct < 1.0 else "WARN" if pct < 5.0 else "FAIL"
    c = "PASS" if crc_errors == 0 else "WARN"
    return [("Lost packets", g, f"{lost} of {total} ({pct:.2f} %)"),
            ("CRC errors", c, f"{crc_errors}")]


class ConsoleReader:
    """Reads the ESP32 USB console in a background thread."""

    expected_rate = 5.0
    unit = "console lines/s"

    def link_results(self) -> List[Tuple[str, str, str]]:
        """Extra link checks (none for the console)."""
        return []

    def __init__(self, port: str, baud: int, log_path: Optional[str]) -> None:
        import serial

        self._serial = serial.Serial(port, baud, timeout=0.2)
        self._lock = threading.Lock()
        self.samples: List[Sample] = []
        self.reboots = 0
        self._stop = False
        self._log = open(log_path, "w", newline="") if log_path else None
        self._writer = csv.writer(self._log) if self._log else None
        if self._writer:
            self._writer.writerow(["t_s", "left_count", "right_count",
                                   "left_deg", "right_deg", "dropped"])
        self._t0 = time.monotonic()
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _run(self) -> None:
        buf = b""
        while not self._stop:
            try:
                buf += self._serial.read(256)
            except Exception:
                break
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                text = raw.decode("utf-8", "replace")
                t = time.monotonic() - self._t0
                if _BOOT in text:
                    with self._lock:
                        self.reboots += 1
                s = parse_line(text, t)
                if s:
                    with self._lock:
                        self.samples.append(s)
                    if self._writer:
                        self._writer.writerow([f"{t:.3f}", s.left, s.right,
                                               s.left_deg, s.right_deg, s.dropped])

    def latest(self) -> Optional[Sample]:
        with self._lock:
            return self.samples[-1] if self.samples else None

    def since(self, t: float) -> List[Sample]:
        with self._lock:
            return [s for s in self.samples if s.t >= t]

    def now(self) -> float:
        return time.monotonic() - self._t0

    def close(self) -> None:
        self._stop = True
        self._thread.join(timeout=1.0)
        self._serial.close()
        if self._log:
            self._log.close()


class BluetoothReader(ConsoleReader):
    """Reads 28-byte telemetry packets from the paired ESP32's SPP port."""

    expected_rate = 50.0
    unit = "packets/s"

    def __init__(self, port: str, log_path: Optional[str]) -> None:  # noqa: D107
        import serial

        print(f"Opening {port} (Bluetooth can take up to ~10 s)...")
        self._serial = serial.Serial(port, 115200, timeout=0.1, write_timeout=2)
        self._lock = threading.Lock()
        self.samples: List[Sample] = []
        self.reboots = 0
        self.lost = 0
        self._last_seq: Optional[int] = None
        self._decoder = PacketStreamDecoder()
        self._stop = False
        self._log = open(log_path, "w", newline="") if log_path else None
        self._writer = csv.writer(self._log) if self._log else None
        if self._writer:
            self._writer.writerow(["t_s", "seq", "left_count", "right_count",
                                   "left_deg", "right_deg"])
        self._t0 = time.monotonic()
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()
        self._serial.write(b"S")  # start streaming
        time.sleep(0.3)
        self._serial.write(b"Z")  # zero both angles at the current position

    def _run(self) -> None:
        while not self._stop:
            try:
                data = self._serial.read(self._serial.in_waiting or 1)
            except Exception:
                break
            if not data:
                continue
            t = time.monotonic() - self._t0
            for pkt in self._decoder.feed(data):
                seq = pkt.sequence_number
                with self._lock:
                    if self._last_seq is not None:
                        gap = (seq - self._last_seq) % (1 << 32)
                        if gap == 0 or gap > (1 << 31):
                            self.reboots += 1
                        elif gap > 1:
                            self.lost += gap - 1
                    self._last_seq = seq
                    self.samples.append(Sample(t, pkt.left_count, pkt.right_count,
                                               pkt.left_angle, pkt.right_angle, 0))
                if self._writer:
                    self._writer.writerow([f"{t:.3f}", seq, pkt.left_count, pkt.right_count,
                                           f"{pkt.left_angle:.3f}", f"{pkt.right_angle:.3f}"])

    def link_results(self) -> List[Tuple[str, str, str]]:
        with self._lock:
            received, lost = len(self.samples), self.lost
        return grade_loss(received, lost, self._decoder.crc_errors)

    def close(self) -> None:
        try:
            self._serial.write(b"P")  # pause streaming
        except Exception:
            pass
        super().close()


# ---------------------------------------------------------------------------
# Interactive steps
# ---------------------------------------------------------------------------
def _count(s: Sample, side: str) -> int:
    return s.left if side == "left" else s.right


def _wait_enter(prompt: str) -> None:
    input(f"\n  {prompt}\n  Press Enter when ready... ")


def _live(reader: ConsoleReader, side: str, seconds: float, start: int) -> List[int]:
    """Shows the count for ``seconds`` and returns all values seen."""
    end = time.monotonic() + seconds
    values: List[int] = []
    while time.monotonic() < end:
        s = reader.latest()
        if s:
            c = _count(s, side)
            values.append(c)
            print(f"\r    {side:5s} {c - start:+7d} counts  "
                  f"{(c - start) * DEG_PER_COUNT:+8.2f} deg   ", end="", flush=True)
        time.sleep(0.1)
    print()
    return values


def _track_until_enter(reader: ConsoleReader, side: str, prompt: str) -> int:
    """Live display while the user moves the shaft; returns the change."""
    start_sample = reader.latest()
    start = _count(start_sample, side) if start_sample else 0
    print(f"\n  {prompt}\n  Press Enter when done.")
    done = threading.Event()
    threading.Thread(target=lambda: (input(), done.set()), daemon=True).start()
    while not done.is_set():
        s = reader.latest()
        if s:
            c = _count(s, side) - start
            print(f"\r    {side:5s} {c:+7d} counts  {c * DEG_PER_COUNT:+8.2f} deg   ",
                  end="", flush=True)
        time.sleep(0.1)
    time.sleep(0.3)  # one more console line after the movement stops
    end = reader.latest()
    print()
    return (_count(end, side) if end else start) - start


def run_steps(reader: ConsoleReader, sides: List[str]) -> List[Tuple[str, str, str]]:
    results: List[Tuple[str, str, str]] = []

    # 1. Link
    time.sleep(1.0)  # let the stream start
    t0 = reader.now()
    time.sleep(3.0)
    n = len(reader.since(t0))
    grade, detail = grade_link(n / 3.0, reader.expected_rate, reader.unit)
    results.append(("Link", grade, detail))
    print(f"\n[1] Link: {grade} - {detail}")
    if n == 0:
        print("    No data. Wrong port (USB: CP210x port; Bluetooth: the paired ESP32's\n"
              "    Outgoing port), firmware not flashed, or another program holds the port.")
        return results

    for side in sides:
        other = "right" if side == "left" else "left"
        print(f"\n========== {side.upper()} ENCODER ==========")

        # 2. Still
        _wait_enter(f"Do not touch the {side} shaft or its cable for 10 s.")
        s0 = reader.latest()
        values = _live(reader, side, 10.0, _count(s0, side) if s0 else 0)
        g, d = grade_still(values)
        results.append((f"{side} still", g, d))
        print(f"  Still: {g} - {d}")

        # 3. Direction
        fwd = _track_until_enter(
            reader, side, f"Turn the {side} shaft about a QUARTER TURN one way (forward).")
        bwd = _track_until_enter(
            reader, side, "Now turn it back the OTHER way, past the start, about half a turn.")
        g, d = grade_direction(fwd, bwd)
        results.append((f"{side} direction", g, d))
        print(f"  Direction: {g} - {d}")

        # 4. Full turn
        _wait_enter(f"Put a mark on the {side} shaft and a matching mark on the body. "
                    "Line them up.")
        delta = _track_until_enter(reader, side,
                                   "Turn EXACTLY one full revolution in one direction, "
                                   "back to the mark.")
        g, d = grade_full_turn(delta)
        results.append((f"{side} full turn", g, d))
        print(f"  Full turn: {g} - {d}")

        # 5. Repeat + 7. crosstalk (other encoder must stay still)
        o0 = reader.latest()
        delta = _track_until_enter(reader, side,
                                   "Line up the marks. Swing the shaft back and forth "
                                   "10 times (various speeds), then stop exactly on the mark.")
        g, d = grade_return(delta)
        results.append((f"{side} return to mark", g, d))
        print(f"  Return: {g} - {d}")
        if len(sides) == 2 and o0 is not None:
            vals = [_count(s, other) for s in reader.since(o0.t)]
            if vals:
                g, d = grade_quiet(max(vals) - min(vals), f"{other} encoder")
                results.append((f"{side} -> {other} crosstalk", g, d))
                print(f"  Crosstalk: {g} - {d}")

        # 6. Cable
        _wait_enter(f"Next: wiggle and bend the {side} encoder CABLE for 10 s "
                    "(near the connector and the breadboard) WITHOUT turning the shaft.")
        s0 = reader.latest()
        values = _live(reader, side, 10.0, _count(s0, side) if s0 else 0)
        spread = max(values) - min(values) if values else 999
        g, d = grade_quiet(spread, "count")
        results.append((f"{side} cable wiggle", g, d))
        print(f"  Cable: {g} - {d}")

    results.extend(reader.link_results())
    if reader.reboots:
        results.append(("Reboots", "FAIL", f"ESP32 restarted {reader.reboots} time(s)"))
    else:
        results.append(("Reboots", "PASS", "none during the test"))
    return results


def live_view(reader: ConsoleReader) -> int:
    """
    Shows both encoders' angles and counts on one updating line until
    Ctrl+C. No steps, no grading.
    """
    print("Live view - both encoders. Ctrl+C to stop.\n")
    t_start = reader.now()
    try:
        while True:
            s = reader.latest()
            if s is None:
                print("\r  waiting for data...", end="", flush=True)
            else:
                recent = reader.since(reader.now() - 2.0)
                rate = len(recent) / 2.0 if reader.now() - t_start > 2.0 else 0.0
                extra = ""
                if isinstance(reader, BluetoothReader):
                    extra = f"  lost {reader.lost}"
                print(f"\r  LEFT {s.left_deg:+8.2f} deg ({s.left:+7d})   "
                      f"RIGHT {s.right_deg:+8.2f} deg ({s.right:+7d})   "
                      f"{rate:5.1f} Hz{extra}   ", end="", flush=True)
            time.sleep(0.1)
    except KeyboardInterrupt:
        print("\nStopped.")
    if reader.reboots:
        print(f"Note: the ESP32 restarted {reader.reboots} time(s) during the view.")
    return 0


def print_summary(results: List[Tuple[str, str, str]]) -> int:
    width = max(len(r[0]) for r in results)
    print("\n================ SUMMARY ================")
    for name, grade, detail in results:
        print(f"  {name:<{width}}  {grade:<4}  {detail}")
    counts: Dict[str, int] = {g: sum(1 for r in results if r[1] == g)
                              for g in ("PASS", "WARN", "FAIL")}
    print(f"\n  PASS {counts['PASS']}   WARN {counts['WARN']}   FAIL {counts['FAIL']}")
    if counts["FAIL"]:
        print("  Hints: no counts -> check signal wires and REF (1.5-1.8 V); "
              "half counts -> one channel missing;\n"
              "  noise / cable fails -> loose jumpers, keep cables away from the "
              "MT3608, add 100 nF REF-GND.")
    return 1 if counts["FAIL"] else 0


def main(argv: Optional[List[str]] = None) -> int:
    p = argparse.ArgumentParser(description="Guided Module 1 encoder bench test (USB console)")
    p.add_argument("--port", help="USB serial port, e.g. COM7 (auto-detected if omitted)")
    p.add_argument("--bluetooth", metavar="PORT",
                   help="test over Bluetooth instead: the ESP32's Outgoing SPP port, e.g. COM6")
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--side", choices=("left", "right", "both"), default="left",
                   help="encoder(s) to test (default: left)")
    p.add_argument("--log", default="module1_bench_log.csv",
                   help="CSV of every console reading ('' to disable)")
    p.add_argument("--list", action="store_true", help="list serial ports and exit")
    p.add_argument("--live", action="store_true",
                   help="just show both angles live (no guided steps); Ctrl+C to stop")
    args = p.parse_args(argv)

    ports = list_ports()
    if args.list:
        for dev, desc in ports:
            print(f"{dev:10s} {desc}")
        return 0
    try:
        if args.bluetooth:
            port = args.bluetooth
            print(f"Module 1 bench test over Bluetooth on {port}.\n"
                  "ESP32 powered (battery OR USB, not both), paired, and not connected to\n"
                  "another app (close the Module 2 window / phone app first).")
            reader: ConsoleReader = BluetoothReader(port, args.log or None)
        else:
            port = args.port or pick_port(ports)
            if not port:
                print("Could not pick a port automatically; pass --port (see --list).")
                return 1
            print(f"Module 1 bench test on {port} (USB console). Battery switch OFF.")
            reader = ConsoleReader(port, args.baud, args.log or None)
    except Exception as exc:
        print(f"Could not open the port: {exc}\nClose any other program using it first.")
        return 1
    if args.live:
        code = live_view(reader)
        reader.close()
        return code
    sides = ["left", "right"] if args.side == "both" else [args.side]
    try:
        results = run_steps(reader, sides)
    except KeyboardInterrupt:
        print("\nStopped.")
        reader.close()
        return 1
    reader.close()
    code = print_summary(results)
    if args.log:
        print(f"\n  Raw readings saved to {args.log}")
    return code


if __name__ == "__main__":
    sys.exit(main())
