"""
Golden Data Generator - Reference Outputs of the Python Implementation

Runs the original Python modules on fixed inputs and writes what they return to
``tests/golden/*.txt``; the C tests compare libkg with these files.

The Python modules are being replaced by calls into libkg, so importing them
from the working tree would compare C with itself. This script therefore reads
them from the last commit before the port (``REFERENCE_COMMIT``)::

    python tests/golden/generate.py            # rewrite the files
    python tests/golden/generate.py --check    # fail if they would change

Text format: one record per line, fields separated by spaces, bytes in hex
("-" = empty), floats in Python's shortest exact form, "#" starts a comment.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import importlib
import io
import math
import random
import struct
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path
from typing import Any, Callable, Dict, List

REFERENCE_COMMIT = "bec4aea"
GOLDEN_DIR = Path(__file__).resolve().parent
REPO_ROOT = GOLDEN_DIR.parents[1]


def load_reference(target: str) -> None:
    """Unpacks the reference Python sources into ``target`` and imports from there."""
    archive = subprocess.run(
        ["git", "archive", REFERENCE_COMMIT, "shared", "module2_interface_rmse/src",
         "module3_mediapipe_simulation/src"],
        cwd=REPO_ROOT, check=True, capture_output=True).stdout
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        tar.extractall(target, filter="data")
    sys.path.insert(0, target)


def hexed(data: bytes) -> str:
    return data.hex() or "-"


# ---- telemetry packets --------------------------------------------------------------------
def make_packet(parser: Any, seq: int, ts: int, lc: int, rc: int, la: float, ra: float) -> bytes:
    body = struct.pack("<2sIIiiff", b"\xAA\x55", seq, ts, lc, rc, la, ra)
    return body + struct.pack("<H", parser.compute_crc16(body))


def packets() -> List[str]:
    """``packet <hex> none`` or ``packet <hex> seq ts lc rc la ra plausible``; ``crc``."""
    parser = importlib.import_module("shared.packet_parser").PacketParser()
    rng = random.Random(1)
    inf, nan = math.inf, math.nan
    frames = [
        make_packet(parser, 0, 0, 0, 0, 0.0, 0.0),
        make_packet(parser, 42, 123456, -120, 345, 12.5, 98.75),
        make_packet(parser, 2**32 - 1, 2**32 - 1, 2**31 - 1, -2**31, -0.0, 1e-40),
        make_packet(parser, 1, 1, 1, 1, 360.0, -360.0),
        make_packet(parser, 1, 1, 1, 1, 360.0001, 0.0),
        make_packet(parser, 1, 1, 1, 1, 0.0, -360.0001),
        make_packet(parser, 1, 1, 1, 1, nan, 0.0),
        make_packet(parser, 1, 1, 1, 1, 0.0, inf),
        make_packet(parser, 1, 1, 1, 1, -inf, 0.0),
    ]
    frames += [make_packet(parser, rng.getrandbits(32), rng.getrandbits(32),
                           rng.randrange(-2**31, 2**31), rng.randrange(-2**31, 2**31),
                           rng.uniform(-400, 400), rng.uniform(-400, 400)) for _ in range(40)]
    good = frames[1]
    frames += [b"", good[:27], good + b"\x00", b"\xBB\xCC" + good[2:], b"\xAA\xAA" + good[2:]]
    frames += [good[:i] + bytes([good[i] ^ 0x10]) + good[i + 1:] for i in range(28)]
    lines = []
    for raw in frames:
        p = parser.parse(raw)
        if p is None:
            lines.append(f"packet {hexed(raw)} none")
        else:
            lines.append(f"packet {hexed(raw)} {p.sequence_number} {p.timestamp_ms} "
                         f"{p.left_count} {p.right_count} {p.left_angle!r} {p.right_angle!r} "
                         f"{int(parser.validate_packet(raw))}")
    for data in (b"", b"\x00", b"123456789", bytes(range(256)), rng.randbytes(1000)):
        lines.append(f"crc {hexed(data)} {parser.compute_crc16(data)}")
    return lines


def stream() -> List[str]:
    """``start`` = new decoder; ``feed <hex> packets crc_errors discarded <seq,...|->``."""
    module = importlib.import_module("shared.packet_parser")
    parser = module.PacketParser()
    rng = random.Random(2)

    def pkt(seq: int) -> bytes:
        return make_packet(parser, seq, seq * 20, seq, -seq, 10.0, 20.0)

    bad = bytearray(pkt(2))
    bad[12] ^= 0xFF
    nested = pkt(3)[:10] + pkt(4)  # a frame cut short, directly followed by a whole one
    fixed = {
        "whole": [pkt(1) + pkt(2) + pkt(3)],
        "bytes": [bytes([b]) for b in pkt(7) + pkt(8)],
        "garbage": [b"\x01\x02\x03boot log\n" + pkt(5)],
        "corrupt": [pkt(1) + bytes(bad) + pkt(3)],
        "half_header": [b"\x00\x00\xAA", pkt(9)[1:]],
        "repeated_aa": [b"\xAA\xAA\xAA", b"\xAA" + pkt(9), b"\xAA", b"\x00"],
        "cut_short": [nested, pkt(5)],
        "headers_only": [b"\xAA\x55" * 40, pkt(6)],
        "empty": [b"", pkt(1)[:5], b"", pkt(1)[5:]],
    }
    chunk_lists = list(fixed.values())
    for _ in range(12):  # random damage and random chunk sizes
        data = bytearray()
        for seq in range(25):
            frame = bytearray(pkt(seq))
            kind = rng.random()
            if kind < 0.15:
                frame[rng.randrange(28)] ^= 1 << rng.randrange(8)
            elif kind < 0.3:
                del frame[rng.randrange(28):]
            elif kind < 0.4:
                frame += rng.choice([b"\xAA", b"\xAA\x55", b"\x55\xAA", rng.randbytes(9)])
            data += frame
        chunks = []
        while data:
            size = rng.choice([1, 2, 5, 13, 28, 29, 64, 200])
            chunks.append(bytes(data[:size]))
            del data[:size]
        chunk_lists.append(chunks)
    lines = []
    for chunks in chunk_lists:
        lines.append("start")
        dec = module.PacketStreamDecoder()
        for chunk in chunks:
            seqs = ",".join(str(p.sequence_number) for p in dec.feed(chunk)) or "-"
            lines.append(f"feed {hexed(chunk)} {dec.packets} {dec.crc_errors} "
                         f"{dec.bytes_discarded} {seqs}")
    return lines


# ---- device commands ----------------------------------------------------------------------
def commands() -> List[str]:
    """
    ``rate|filter|ratio|direction|clamp <values> <line hex|error>`` for the builders,
    ``parse <line hex> <none | letter value left right ratio> <description hex>``.
    """
    dc = importlib.import_module("shared.device_commands")

    def built(call: Callable[[], str]) -> str:
        try:
            return hexed(call().encode())
        except dc.CommandError:
            return "error"

    lines = []
    for hz in (-2**31, -1, 0, 1, 2, 50, 199, 200, 201, 2**31 - 1):
        lines.append(f"rate {hz} {built(lambda: dc.build_rate(hz))}")
    for ns in (-1, 0, 1, 1000, 9999, 10000, 10001):
        lines.append(f"filter {ns} {built(lambda: dc.build_filter(ns))}")
    for ratio in (math.nan, math.inf, -2.0, 0.0, 0.0999999, 0.1, 1 / 3, 0.5, 1.0, 1.0000001, 2.0,
                  2.5, 3.14159265, 9.9999996, 10.0, 10.000001):
        lines.append(f"ratio {ratio!r} {built(lambda: dc.build_ratio(ratio))}")
    for left in (-2, -1, 0, 1, 2):
        for right in (-1, 0, 1):
            lines.append(f"direction {left} {right} "
                         f"{built(lambda: dc.build_direction(left, right))}")
    for enabled in (0, 1):
        lines.append(f"clamp {enabled} {built(lambda: dc.build_clamp(bool(enabled)))}")

    texts = ["", " ", "\n", "Z", "S", "P", "z", " s \r\n", "ZZ", "Z1", "P 1", "R", "R50", "r50",
             " R50 \n", "R 50", "R+50", "R-50", "R050", "R1", "R200", "R0", "R201", "R50.0",
             "R50abc", "R5 0", "R0x10", "R99999999999999999999", "R\t50", "F0", "F1000", "F10000",
             "F10001", "F-1", "F", "f 5", "G", "G2.0", "G2", "G.5", "G5.", "G.", "G1e0", "G1e",
             "G1e1", "G1E+1", "G25e-1", "G+2.5",
             "G-2.5", "G0.1", "G0.09999", "G10", "G10.0001", "Gnan",
             "Ginf", "G0x1p1", "G2,5", "G 2.5 ", "G1e999", "G3.14159265", "D1", "D1,-1", "D-1,1",
             "D+1,+1", "D 1 , -1 ", "D1;1", "D1,", "D,1", "D2,1", "D1,2", "D1,1,1", "D0,0", "C",
             "C0", "C1", "C2", "Cyes", "C 1", "C01", "c1", "X99", "50", "?", "it's", 'a"b', "'\"",
             "back\\slash", "tab\there", "bell\x07", "del\x7f"]
    for text in texts:
        parsed = dc.parse(text)
        if parsed is None:
            fields = "none"
        else:
            letter, value = parsed
            left, right = value if letter == "D" else (0, 0)
            ratio = value if letter == "G" else 0.0
            number = int(value) if letter in "RFC" else 0
            fields = f"{letter} {number} {left} {right} {ratio!r}"
        lines.append(f"parse {hexed(text.encode())} {fields} {hexed(dc.describe(text).encode())}")
    return lines


# ---- One Euro filter ----------------------------------------------------------------------
def one_euro() -> List[str]:
    """
    ``filter hold|restart min_cutoff beta d_cutoff`` starts a filter, then
    ``<x> <time> <output>``: time is the timestamp for "hold" (landmark_filter.py)
    and the step for "restart" (body_motion.py). body_motion.py gets no NaN: its
    answer to NaN was a bug and is not a reference.
    """
    hold = importlib.import_module("module3_mediapipe_simulation.src.landmark_filter")
    restart = importlib.import_module("module2_interface_rmse.src.body_motion")
    rng = random.Random(3)
    lines = []

    def signal(k: int, scale: float) -> float:
        # Rounded: sin() and gauss() differ in the last bit between C libraries, and the
        # inputs must be the same on every platform.
        step = scale if 60 <= k < 90 else 0.0
        return round(scale * math.sin(k / 15.0) + step + rng.gauss(0.0, 0.01 * scale), 9)

    for params, scale in (((1.0, 2.0, 1.0), 0.3), ((0.2, 0.05, 0.3), 90.0), ((1.6, 0.0, 1.0), 1.0)):
        f = hold.OneEuroFilter(*params)
        lines.append("filter hold {!r} {!r} {!r}".format(*params))
        t = 100.0
        for k in range(150):
            t += rng.choice([1 / 30, 1 / 28, 1 / 60, 0.2, 1e-4])
            x = signal(k, scale)
            if k in (0, 40, 41):
                x = math.nan
            elif k == 70:
                x = math.inf
            when = t - 0.5 if k == 100 else t  # k = 100: time runs backwards
            lines.append(f"{x!r} {when!r} {f.update(x, when)!r}")
            if k == 120:
                lines.append(f"{x + 1!r} {when!r} {f.update(x + 1, when)!r}")
    for params, scale in (((1.6, 6.0, 1.0), 0.4), ((1.0, 2.0, 1.0), 0.3)):
        g = restart.OneEuroFilter(*params)
        lines.append("filter restart {!r} {!r} {!r}".format(*params))
        for k in range(150):
            dt = -0.01 if k == 100 else 0.0 if k == 120 else rng.choice([1 / 30, 1 / 60, 1e-3, 0.5])
            x = signal(k, scale)
            lines.append(f"{x!r} {dt!r} {g.update(x, dt)!r}")
    return lines


FILES: Dict[str, Callable[[], List[str]]] = {
    "packets.txt": packets,
    "stream.txt": stream,
    "commands.txt": commands,
    "one_euro.txt": one_euro,
}


def main() -> int:
    parser = argparse.ArgumentParser(description="Writes the golden data of the C tests.")
    parser.add_argument("--check", action="store_true",
                        help="compare with the files instead of writing them")
    args = parser.parse_args()
    sys.dont_write_bytecode = True
    changed = []
    with tempfile.TemporaryDirectory() as folder:
        load_reference(folder)
        for name, build in FILES.items():
            note = " ".join((build.__doc__ or "").split())
            text = (f"# Generated by tests/golden/generate.py from {REFERENCE_COMMIT}. "
                    f"Do not edit.\n# {note}\n" + "\n".join(build()) + "\n")
            path = GOLDEN_DIR / name
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                changed.append(name)
                if not args.check:
                    path.write_text(text, encoding="utf-8", newline="\n")
    print(f"{'differs' if args.check else 'written'}: {', '.join(changed) or 'nothing'}")
    return 1 if args.check and changed else 0


if __name__ == "__main__":
    sys.exit(main())
