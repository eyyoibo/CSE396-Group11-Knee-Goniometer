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
("-" = empty), floats in Python's shortest exact form, "#" starts a comment. The
files of stage 2 on (agreement.txt ...) hold results that went through sin(),
exp() and the like, so they are rounded to ten decimals and compared with a
tolerance of 1e-9.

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
from typing import Any, Callable, Dict, Iterable, List, Tuple

REFERENCE_COMMIT = "bec4aea"
GOLDEN_DIR = Path(__file__).resolve().parent
REPO_ROOT = GOLDEN_DIR.parents[1]


def load_reference(target: str) -> None:
    """Unpacks the reference Python sources into ``target`` and imports from there."""
    archive = subprocess.run(
        ["git", "archive", REFERENCE_COMMIT, "shared", "scripts", "module2_interface_rmse/src",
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


# ---- encoder and camera comparison --------------------------------------------------------
def num(value: Any) -> str:
    """A number for the files that are compared with a tolerance (ten decimals)."""
    return "nan" if value is None else repr(round(float(value), 10))


def nums(values: Iterable[Any]) -> str:
    return " ".join(num(v) for v in values)


def agreement() -> List[str]:
    """
    ``pair encoder camera`` lines, then ``result n mae rmse bias sd upper_loa lower_loa
    peak_flexion peak_discrepancy peak_abs_discrepancy`` over the pairs since the last result.
    """
    module = importlib.import_module("module2_interface_rmse.src.comparison")
    rng = random.Random(4)
    nan, inf = math.nan, math.inf
    noisy = []
    for _ in range(300):
        encoder = round(rng.uniform(-5, 130), 3)
        camera = round(encoder * 0.97 + 2.0 + rng.uniform(-4, 4), 3)
        noisy.append((nan if rng.random() < 0.05 else encoder,
                      rng.choice([nan, inf, -inf]) if rng.random() < 0.1 else camera))
    cases = [[], [(nan, nan)], [(10.0, nan), (nan, 10.0), (inf, 1.0)], [(10.0, 12.5)],
             [(30.0, 30.0)] * 5, [(90.0, 80.0), (90.0, 95.0), (20.0, 21.0)],
             [(-3.0, -1.0), (-7.0, -9.0)], [(0.0, 0.0), (1e6, 1e6 + 0.001)], noisy]
    lines = []
    for pairs in cases:
        comparison = module.LiveComparison()
        for k, (encoder, camera) in enumerate(pairs):
            comparison.add(k * 0.02, "left", encoder, camera)
            lines.append(f"pair {encoder!r} {camera!r}")
        s = comparison.session_stats()
        lines.append(f"result {s['n']} " + nums(s[k] for k in (
            "mae", "rmse", "bias", "sd", "upper_loa", "lower_loa", "peak_flexion",
            "peak_discrepancy", "peak_abs_discrepancy")))
    return lines


def comparison() -> List[str]:
    """
    ``start keep_s max_gap_s offset_window window_s max_wait_s`` creates everything, then
    ``packet host_time device_ms left right t``, ``value t side angle``, ``push t side camera``,
    ``process now count`` followed by ``pair t difference`` lines, and
    ``window n valid_fraction mae rmse bias``.
    """
    module = importlib.import_module("module2_interface_rmse.src.comparison")
    rng = random.Random(5)
    lines = []
    # (settings, first device timestamp, seconds, restart after this many packets)
    for settings, first_ms, seconds, restart in (
            ((15.0, 0.06, 500, 5.0, 0.5), 2**32 - 2500, 5.0, None),  # the counter wraps
            ((1.0, 0.06, 40, 1.0, 0.1), 1000, 4.0, 120),  # the ESP32 restarts
            ((15.0, 0.02, 500, 0.0, 0.0), 0, 0.5, None)):
        keep_s, max_gap_s, offset_window, window_s, max_wait_s = settings
        history = module.EncoderHistory(keep_s, offset_window, max_gap_s)
        live = module.LiveComparison(window_s)
        pairer = module.CameraPairer(history, live, max_wait_s)
        lines.append("start " + " ".join(repr(v) for v in settings))
        events = []
        for k in range(int(seconds * 50)):
            sent = 500.0 + k * 0.02
            if rng.random() < 0.06 or 60 <= k < 66:
                continue  # lost, or the link was down for a moment
            ms = k * 20 if restart is None or k < restart else (k - restart) * 20 + 7
            ms = (ms + (first_ms if restart is None or k < restart else 0)) % 2**32
            late = 0.3 if k == 90 else rng.uniform(0.008, 0.045)
            events.append((round(sent + late, 6), "packet", ms, k))
        for k in range(int(seconds * 30)):
            taken = 500.0 + k / 30
            events.append((round(taken + 0.02, 6), "camera", round(taken, 6), k))
        for host, kind, value, k in sorted(events):
            angle = round(abs(k % 80 - 40) * 2.25 + rng.uniform(-0.5, 0.5), 3)
            if kind == "packet":
                right = round(angle / 3, 3)
                t = history.add(host, value, angle, right)
                lines.append(f"packet {host!r} {value} {angle!r} {right!r} {num(t)}")
            else:
                side = "left" if k % 50 < 35 else "right"
                camera = math.nan if rng.random() < 0.1 else angle
                pairer.push(value, side, camera)
                lines.append(f"push {value!r} {side} {camera!r}")
            pairs = pairer.process(host)
            lines.append(f"process {host!r} {len(pairs)}")
            lines += [f"pair {num(t)} {num(difference)}" for t, difference in pairs]
            if k % 5 == 0:
                at = round(host - rng.uniform(-0.05, 1.5), 6)
                side = rng.choice(["left", "right"])
                lines.append(f"value {at!r} {side} {num(history.value_at(at, side))}")
                w = live.window_stats()
                lines.append(f"window {w['n']} " + nums(
                    w[key] for key in ("valid_fraction", "mae", "rmse", "bias")))
    return lines


# ---- link statistics ----------------------------------------------------------------------
def link_stats() -> List[str]:
    """
    ``start rate_window_s spacing_window``, ``update seq device_ms host_time`` and
    ``snapshot now rate_hz received lost loss_percent restarts mean_ms max_ms last_seq age_s``.
    """
    module = importlib.import_module("module2_interface_rmse.src.link_stats")
    rng = random.Random(6)
    top = 2**32
    clean = [(k, k * 20) for k in range(150)]
    wrap = [((top - 40 + k) % top, (top - 390 + k * 20) % top) for k in range(100)]
    lossy = [(k, k * 20 + rng.choice([0, 0, 1])) for k in range(200) if rng.random() > 0.1]
    lossy_wrap = [p for p in wrap if rng.random() > 0.2]
    restart = clean[:60] + clean[:30] + [(29, 580)] + clean[30:40]
    odd = [(0, 0), (1, 20), (2, 10_019), (3, 20_019), (2**31 + 3, 5), (4, 25), (5, 24),
           (5, 24), (top - 1, 0), (0, 30)]
    cases = [((2.0, 100), clean), ((2.0, 100), wrap), ((2.0, 100), lossy),
             ((1.0, 10), lossy_wrap), ((2.0, 100), restart), ((0.5, 3), odd), ((2.0, 100), [])]
    lines = []
    for (window, spacing), sequence in cases:
        stats = module.LinkStats(window, spacing)
        lines.append(f"start {window!r} {spacing}")
        host = 50.0

        def snapshot(now: float) -> str:
            s = stats.snapshot(now)
            seq = -1 if s["last_seq"] is None else s["last_seq"]
            return (f"snapshot {now!r} {num(s['rate_hz'])} {s['received']} {s['lost']} "
                    f"{num(s['loss_percent'])} {s['restarts']} {num(s['device_dt_mean_ms'])} "
                    f"{num(s['device_dt_max_ms'])} {seq} {num(s['age_s'])}")

        lines.append(snapshot(host))
        for k, (seq, ms) in enumerate(sequence):
            host = round(host + rng.uniform(0.0, 0.04), 6)
            stats.update(seq, ms, host)
            lines.append(f"update {seq} {ms} {host!r}")
            if k % 9 == 0 or len(sequence) < 20:
                lines.append(snapshot(round(host + rng.uniform(0.0, 0.1), 6)))
        lines += [snapshot(host + 1.5), snapshot(host + 10.0)]
    return lines


# ---- session recording --------------------------------------------------------------------
def session_csv() -> List[str]:
    """
    ``header <hex>``, ``name year month day hour minute second <subject hex> <task hex>
    <file name hex>`` and ``row timestamp_ms seq left_count right_count left_angle right_angle
    side|none camera_angle camera_ankle visibility valid <line hex>``; the numbers are formatted
    like in main_window.py.
    """
    module = importlib.import_module("module2_interface_rmse.src.csv_logger")
    rng = random.Random(7)
    lines = []
    with tempfile.TemporaryDirectory() as folder:
        logger = module.CSVLogger(folder)
        original = module.datetime
        for when, subject, task in (((2026, 1, 2, 3, 4, 5), "SUBJ_01", "SQUAT"),
                                    ((2026, 12, 31, 23, 59, 59), "Çağrı 2", "a.b-c"),
                                    ((2026, 7, 8, 9, 0, 0), "S", "T")):
            moment = original(*when)
            module.datetime = type("Fixed", (), {"now": staticmethod(lambda: moment)})
            try:
                path = logger.start_session(subject, task)
            finally:
                module.datetime = original
            lines.append(f"name {' '.join(str(v) for v in when)} {hexed(subject.encode())} "
                         f"{hexed(task.encode())} {hexed(path.name.encode())}")

        nan = math.nan
        rows = [(0, 0, 0, 0, 0.0, 0.0, "none", nan, nan, nan, 0),
                (2**32 - 1, 2**32 - 1, 2**31 - 1, -2**31, 360.0, -360.0, "left", 180.0, -90.0,
                 1.0, 1),
                (1, 2, -3, 4, -0.0, -0.00001, "right", nan, 12.3456, 0.0004, 0),
                # exactly between two decimals: the even one is written
                (1, 2, 3, 4, 0.03125, 0.09375, "left", 0.0625, 0.1875, 0.5, 1)]
        for _ in range(30):
            count = rng.randrange(-9000, 9000)
            rows.append((rng.getrandbits(32), rng.getrandbits(32), count, -count,
                         round(count * 0.018, 6), round(rng.uniform(-10, 150), 6),
                         rng.choice(["left", "right"]), round(rng.uniform(0, 150), 6),
                         round(rng.uniform(-40, 30), 6), round(rng.random(), 6), 1))
        for ts, seq, lc, rc, la, ra, side, knee, ankle, vis, valid in rows:
            row: Dict[str, Any] = {
                "timestamp_ms": ts, "seq": seq, "left_count": lc, "right_count": rc,
                "left_angle": f"{la:.4f}", "right_angle": f"{ra:.4f}", "valid_flag": valid}
            if side != "none":
                row.update(camera_side=side, visibility=f"{vis:.3f}",
                           camera_angle=f"{knee:.3f}" if math.isfinite(knee) else "",
                           camera_ankle=f"{ankle:.3f}" if math.isfinite(ankle) else "")
            logger.log_row(row)
        logger.end_session()
        written = path.read_bytes().split(b"\r\n")
    lines.append(f"header {hexed(written[0])}")
    for row_values, text in zip(rows, written[1:]):
        fields = " ".join(v if isinstance(v, str) else repr(v) for v in row_values)
        lines.append(f"row {fields} {hexed(text)}")
    return lines


# ---- the skeleton of the 3D character -----------------------------------------------------
def body_motion() -> List[str]:
    """
    ``world left right sitting`` and ``image aspect scale`` (of that world) with 33 landmark
    lines; ``hinge side degrees`` with five joints (hip knee ankle heel toe) before and after;
    ``motion knees_from_encoders``; ``frame t aspect left right has_image has_world`` with 33
    lines ``x y z visibility wx wy wz px py pz seen`` and then ``state name root_x root_y``.
    """
    module = importlib.import_module("module2_interface_rmse.src.body_motion")
    rng = random.Random(8)
    nan = math.nan
    lines = []
    for left, right, sitting in ((0.0, 0.0, False), (45.0, 100.0, False), (90.0, 20.0, True),
                                 (-20.0, 200.0, False), (nan, 60.0, True)):
        world = module.synthetic_world_landmarks(left, right, sitting)
        lines.append(f"world {left!r} {right!r} {int(sitting)}")
        lines += [nums(lm) for lm in world]
        aspect, scale = rng.choice([(16 / 9, 0.45), (4 / 3, 0.3)])
        lines.append(f"image {aspect!r} {scale!r}")
        lines += [nums(lm) for lm in module.image_landmarks_from_world(world, aspect, scale)]

    joints = {"left": (23, 25, 27, 29, 31), "right": (24, 26, 28, 30, 32)}
    for k in range(24):
        side = rng.choice(["left", "right"])
        points = list(module.REST_POSE[i] for i in range(33))
        if k >= 4:  # the first ones start from the straight leg
            points = [tuple(round(c + rng.uniform(-0.15, 0.15), 4) for c in p) for p in points]
        degrees = round(rng.uniform(-10, 170), 2)
        lines.append(f"hinge {side} {degrees!r}")
        lines.append(nums(c for i in joints[side] for c in points[i]))
        module.set_knee_flexion(points, side, degrees)
        lines.append(nums(c for i in joints[side] for c in points[i]))

    def scenario(k: int) -> Tuple[float, float, bool, bool]:
        """Visibility, sideways position, person found and world landmarks of frame k."""
        visibility = 0.4 if 10 <= k < 13 else 0.2 if 13 <= k < 16 else 0.95
        return visibility, 0.5 + 0.01 * k, not 20 <= k < 28, k < 30

    for from_encoders in (0, 1):
        motion = module.BodyMotion(bool(from_encoders))
        lines.append(f"motion {from_encoders}")
        t = 10.0
        for k in range(36):
            t = round(t + (0.7 if k in (22, 24) else 0.0 if k == 5 else 0.0333), 4)
            visibility, middle, found, has_world = scenario(k)
            knee = 5.0 + 3.0 * k
            world = module.synthetic_world_landmarks(knee, 100.0 - knee / 2, k >= 18)
            image = module.image_landmarks_from_world(world, 16 / 9)
            world = [tuple(round(c + rng.uniform(-0.01, 0.01), 4) for c in lm[:3])
                     + (0.95,) for lm in world]
            image = [(round(x + middle - 0.5, 4), round(y, 4), round(rng.uniform(-0.1, 0.1), 4),
                      visibility if i in (23, 25, 28, 11) else 0.95)
                     for i, (x, y, _z, _v) in enumerate(image)]
            if k == 8:
                image[27] = (image[27][0], 0.99, 0.0, 0.95)  # at the edge of the picture
            encoder = (nan if k % 7 == 3 else round(knee + 1.5, 2), round(98.0 - knee / 2, 2))
            frame = motion.update(t, image if found else None, world if has_world else None,
                                  16 / 9, encoder)
            lines.append(f"frame {t!r} {16 / 9!r} {encoder[0]!r} {encoder[1]!r} "
                         f"{int(found)} {int(has_world)}")
            lines += [f"{nums(image[i])} {nums(world[i][:3])} {nums(frame.points[i])} "
                      f"{int(frame.seen[i])}" for i in range(33)]
            lines.append(f"state {frame.state} {nums(frame.root[:2])}")
    return lines


# ---- the stick figure ---------------------------------------------------------------------
def flat_pose(pose: Any) -> str:
    """up, lateral, nose, then thigh, shank, foot, upper arm and forearm, left before right."""
    vectors = [pose.up, pose.lateral, pose.nose]
    for part in (pose.thigh, pose.shank, pose.foot, pose.upper_arm, pose.forearm):
        vectors += [part["left"], part["right"]]
    return nums(c for v in vectors for c in v)


def figure() -> List[str]:
    """
    ``leg hip_x hip_y thigh shank foot knee ankle sitting`` + knee, ankle, toe;
    ``distance px py ax ay bx by result``; ``pose left right ankle_left ankle_right sitting``
    + 13 directions, then ``joints`` (17 points) and ``measures flexion_left flexion_right
    ground_offset``; ``camera yaw pitch zoom scale center_x center_y pivot``, then
    ``project x y z`` + x y depth scale, ``drag dx dy deg_per_px`` + yaw pitch,
    ``zoom factor`` + zoom, ``knee z x y sitting`` + angle for that camera.
    """
    module = importlib.import_module("module2_interface_rmse.src.figure3d")
    rng = random.Random(9)
    nan = math.nan
    lines = []

    def some(low: float, high: float) -> float:
        return round(rng.uniform(low, high), 3)

    for k in range(24):
        hip = (some(-5, 5), some(-5, 5))
        lengths = (some(1, 10), some(1, 10), some(0, 3))
        knee, ankle = [(nan, nan), (0.0, 0.0), (90.0, math.inf)][k] if k < 3 else (
            some(-10, 150), some(-40, 40))
        leg = module.leg_points(hip, *lengths, knee, ankle, k % 2 == 1)
        lines.append(f"leg {nums(hip + lengths + (knee, ankle))} {k % 2} "
                     + nums(leg["knee"] + leg["ankle"] + leg["toe"]))
    for k in range(20):
        p, a, b = ((some(-5, 5), some(-5, 5)) for _ in range(3))
        b = a if k < 2 else b
        lines.append(f"distance {nums(p + a + b)} {num(module.distance_to_segment(p, a, b))}")
    for k in range(16):
        left, right = [(0.0, 0.0), (nan, 0.0), (90.0, 0.0)][k] if k < 3 else (
            some(5, 150), some(5, 150))
        side, ankle = rng.choice([("", 10.0), ("left", some(-30, 30)), ("right", nan)])
        pose = module.encoder_pose(left, right, k % 3 == 2, side, ankle)
        ankles = (ankle if side == "left" else 0.0, ankle if side == "right" else 0.0)
        lines.append(f"pose {nums((left, right) + ankles)} {int(k % 3 == 2)} {flat_pose(pose)}")
        j = module.pose_joints(pose)
        points = [j["top"], j["head"], j["nose"]] + [
            j[f"{role}_{name}"] for name in ("shoulder", "elbow", "hand", "hip", "knee", "ankle",
                                             "toe") for role in ("left", "right")]
        lines.append("joints " + nums(c for p in points for c in p))
        lines.append("measures " + nums((module.knee_flexion_deg(pose, "left"),
                                         module.knee_flexion_deg(pose, "right"),
                                         module.ground_offset(pose))))
    for k in range(8):
        cam = module.Camera3D()
        if k:
            cam.yaw_deg, cam.pitch_deg, cam.zoom = some(-180, 180), some(-10, 75), some(0.4, 3)
        cam.scale, cam.center = some(50, 200), (some(0, 400), some(0, 400))
        cam.pivot = (0.1, some(-1, 1), 0.0)
        lines.append("camera " + nums((cam.yaw_deg, cam.pitch_deg, cam.zoom, cam.scale)
                                      + cam.center + cam.pivot))
        for _ in range(6):
            p = (some(-2, 2), some(-2, 2), some(-9, 2))
            lines.append(f"project {nums(p)} {nums(cam.project(p))}")
        for _ in range(3):
            z, target, sitting = some(-0.2, 0.2), (some(0, 400), some(0, 400)), rng.random() < 0.5
            angle = module.knee_angle_from_screen(cam, z, target, sitting)
            lines.append(f"knee {num(z)} {nums(target)} {int(sitting)} {num(angle)}")
        for _ in range(4):
            dx, dy, gain = some(-900, 900), some(-90, 90), rng.choice([0.5, 1.0])
            cam.orbit(dx, dy, gain)
            lines.append(f"drag {nums((dx, dy, gain, cam.yaw_deg, cam.pitch_deg))}")
            factor = some(0.4, 2.5)
            cam.zoom_by(factor)
            lines.append(f"zoom {nums((factor, cam.zoom))}")
    return lines


def retarget() -> List[str]:
    """
    ``synthetic left right aspect facing`` + 33 landmark lines; ``tracker smoothing depth_gain``;
    ``frame now aspect`` + 33 landmark lines, then ``legs out_left out_right seen_left
    seen_right``, ``single`` (the pose of that frame alone, depth gain 1) and ``tracked`` (the
    tracker's pose), both as 13 directions.
    """
    module = importlib.import_module("module2_interface_rmse.src.pose_retarget")
    encoder_pose = importlib.import_module("module2_interface_rmse.src.figure3d").encoder_pose
    rng = random.Random(10)
    lines = []
    for left, right, aspect, facing in ((0.0, 0.0, 16 / 9, 1.0), (70.0, 20.0, 4 / 3, -1.0)):
        pose = encoder_pose(left, right)
        lines.append(f"synthetic {left!r} {right!r} {aspect!r} {facing!r}")
        lines += [nums(lm) for lm in module.synthetic_landmarks(pose, aspect, facing)]
    for smoothing, gain in ((0.5, 0.5), (1.0, 1.0)):
        tracker = module.PoseTracker(smoothing, gain)
        lines.append(f"tracker {smoothing!r} {gain!r}")
        now = 3.0
        for k in range(24):
            now = round(now + rng.choice([0.033, 0.2, 0.5]) * (-1 if k == 6 else 1), 4)
            pose = encoder_pose(10.0 + 4 * k, 110.0 - 3 * k)
            landmarks = [tuple(round(c + rng.uniform(-0.01, 0.01), 5) for c in lm[:3]) + (lm[3],)
                         for lm in module.synthetic_landmarks(pose, 16 / 9)]
            hidden = {3: (25,), 4: (23, 24), 5: (11,), 7: (7, 13), 8: (0, 7, 8), 9: (16, 32),
                      20: range(33)}.get(k, ())
            outside = {5: (24,), 6: (23, 24), 21: (11, 12), 22: (24, 28)}.get(
                k, (27,) if 10 <= k < 16 else (24, 25, 26) if 16 <= k < 19 else ())
            for i in hidden:
                landmarks[i] = landmarks[i][:3] + (0.39,)
            for i in outside:
                landmarks[i] = (landmarks[i][0], 1.3) + landmarks[i][2:]
            lines.append(f"frame {now!r} {16 / 9!r}")
            lines += [nums(lm) for lm in landmarks]
            lines.append("legs " + " ".join(str(int(test(landmarks, role))) for test in (
                module.leg_out_of_frame, module.leg_is_seen) for role in ("left", "right")))
            lines.append("single " + flat_pose(module.pose_from_landmarks(landmarks, 16 / 9)))
            lines.append("tracked " + flat_pose(tracker.update(landmarks, 16 / 9, now)))
    return lines


# ---- console tools ------------------------------------------------------------------------
def synthetic() -> List[str]:
    """
    ``config motion_hz min max offset`` (no noise), then ``at elapsed_s angle timestamp_ms
    left_count right_count left_angle right_angle``, the packet of that moment.
    ``counts angle count`` converts one angle.
    """
    module = importlib.import_module("shared.synthetic_data_generator")
    rng = random.Random(11)
    lines = []
    for freq, low, high, offset in ((0.5, 0.0, 120.0, 2.0), (0.8, 10.0, 90.0, 0.0),
                                    (0.0, 30.0, 30.0, -40.0), (1.3, -60.0, 260.0, 5.0)):
        generator = module.SyntheticDataGenerator(module.GeneratorConfig(
            motion_freq=freq, min_angle=low, max_angle=high, left_right_offset=offset,
            noise_std=0.0))
        generator._start_time = 0.0
        lines.append(f"config {freq!r} {low!r} {high!r} {offset!r}")
        times = [0.0, 0.5, 1.0, 4294967.3] + [round(rng.uniform(0, 100), 4) for _ in range(40)]
        for elapsed in times:
            clock, module.time.monotonic = module.time.monotonic, lambda: elapsed
            try:
                frame = generator._next_packet()
            finally:
                module.time.monotonic = clock
            _, _, stamp, left, right, left_deg, right_deg, _ = struct.unpack("<2sIIiiffH", frame)
            lines.append(f"at {elapsed!r} {num(generator.generate_angle(elapsed))} {stamp} {left} "
                         f"{right} {num(left_deg)} {num(right_deg)}")
    for angle in (0.0, 0.009, 0.027, 0.045, -0.009, -0.03, 90.0, 180.0, 359.99, 1e9, -1e9):
        lines.append(f"counts {angle!r} {generator.angle_to_counts(angle)}")
    return lines


def bench() -> List[str]:
    """
    ``line text row``: a console line and its CSV row at t = 12.3456 (both as hex, "-" = no
    reading). ``grade rule result detail arguments...``: the detail as hex.
    """
    module = importlib.import_module("scripts.module1_bench_test")
    rng = random.Random(12)
    base = ("\x1b[0;32mI (12345) GONIO: LEFT  count=  1234 angle=  22.21 deg | "
            "RIGHT count=   -56 angle=  -1.01 deg | dropped=3\x1b[0m")
    plain = "LEFT count={} angle={} deg | RIGHT count={} angle={} deg | dropped={}"
    texts = [base, "", "LEFT", "I (10) GONIO: Waiting for a Bluetooth host", "LEFT " + base,
             plain.format(0, "0.00", 0, "-0.00", 0), plain.format(-2147483648, 5, 7, "100.0", 12),
             plain.format("007", ".5", 2147483647, "-7.", "9 and more"),
             plain.format("--5", 1, 1, 1, 1), plain.format(1, "-", 1, 1, 1),
             plain.format(1, 1, 1, 1, " 1"), plain.format(1, 1, 1, 1, "-1"),
             plain.format("", 1, 1, 1, 1), plain.format(1, "0.1234567", 1, "123456.78", 1),
             "LEFT\tcount=\t1\tangle=1.5deg|RIGHT\tcount=1\tangle=1.5deg|dropped=1\r",
             "LEFTcount=1 angle=1 deg | RIGHT count=1 angle=1 deg | dropped=1",
             "LEFT count=1angle=1 deg | RIGHT count=1 angle=1 deg | dropped=1",
             "LEFT count=1 angle=1 deg | RIGHTcount=1 angle=1 deg | dropped=1",
             "LEFT count=1 angle=1 deg RIGHT count=1 angle=1 deg | dropped=1",
             "LE\x1b[1mFT count=1 angle=1 d\x1b[0;31meg | RIGHT count=1 angle=1 deg | dropped=1",
             "LE\x1b[1xFT count=1 angle=1 deg | RIGHT count=1 angle=1 deg | dropped=1"]
    for _ in range(150):  # one lost, doubled or changed character
        k = rng.randrange(len(base))
        texts.append(base[:k] + rng.choice(["", base[k] * 2, rng.choice(" -.0|x")]) + base[k + 1:])
    lines = []
    for text in texts:
        try:
            s = module.parse_line(text)
        except ValueError:  # "1.2.3" ended the reader thread; fixed later, now no reading
            s = None
        row = "" if s is None else ",".join(str(v) for v in (
            f"{12.3456:.3f}", s.left, s.right, s.left_deg, s.right_deg, s.dropped))
        lines.append(f"line {hexed(text.encode())} {hexed(row.encode())}")

    def grade(rule: str, result: Tuple[str, str], *arguments: Any) -> None:
        lines.append(f"grade {rule} {result[0]} {hexed(result[1].encode())} "
                     + " ".join(str(a) for a in arguments))

    for values in ([], [5, 5], [100, 101, 100, 102], [0, 3, 0], [100, 105, 110], [0, 11, 0],
                   [-50, 0, 50], [-2147483648, 0, 2147483647]):
        grade("still", module.grade_still(values), *values)
    for move in ((5000, -9000), (-5000, 9000), (5000, 4000), (-5000, -4000), (100, -9000),
                 (499, -500), (500, -500), (500, -499), (0, 0)):
        grade("direction", module.grade_direction(*move), *move)
    for delta in (20000, 20050, -19900, 20200, 20201, 19500, 19000, 18999, -21000, -21001, 12000,
                  11999, 10000, -10000, 8001, 8000, 6000, 5999, 0, 40000):
        grade("turn", module.grade_full_turn(delta), delta)
    for delta in (0, -8, 10, -11, 30, 50, -51, 200):
        grade("return", module.grade_return(delta), delta)
    for spread in (0, 2, 3, 10, 11, 999):
        grade("quiet", module.grade_quiet(spread, "right encoder"), spread)
    for rate, expected in ((49.0, 50.0), (5.1, 5.0), (20.0, 50.0), (35.0, 50.0), (65.0, 50.0),
                           (65.4, 50.0), (0.0, 5.0), (11 / 3, 5.0), (10 / 3, 5.0)):
        grade("link", module.grade_link(rate, expected, "packets/s"), rate, expected)
    for received, lost, crc in ((995, 5, 0), (900, 100, 2), (970, 30, 2), (0, 0, 0), (99, 1, 1),
                                (95, 5, 0), (9999, 0, 0), (1, 4294967295, 0)):
        for rule, result, detail in module.grade_loss(received, lost, crc):
            grade(rule.split()[0], (result, detail), received, lost, crc)
    return lines


FILES: Dict[str, Callable[[], List[str]]] = {
    "packets.txt": packets,
    "stream.txt": stream,
    "commands.txt": commands,
    "one_euro.txt": one_euro,
    "agreement.txt": agreement,
    "comparison.txt": comparison,
    "link_stats.txt": link_stats,
    "session_csv.txt": session_csv,
    "body_motion.txt": body_motion,
    "figure.txt": figure,
    "retarget.txt": retarget,
    "synthetic.txt": synthetic,
    "bench.txt": bench,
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
