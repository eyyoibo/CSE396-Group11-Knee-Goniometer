"""
Generates the golden data of the camera calculations from the Python reference.

The C tests in tests/core/ replay these files and must give the same results.
Run it from the repository root after a change of the Python reference:

    python tests/golden/generate_vision.py

Format: whitespace-separated tokens, one record per line, '#' starts a comment
line. Floats are written with full precision, missing values as ``nan``.
Record types are described at the top of each file.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import importlib.util
import math
import sys
from pathlib import Path
from types import SimpleNamespace
from typing import Any, Iterable, List

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from module3_mediapipe_simulation.src import camera_controls as cc  # noqa: E402
from module3_mediapipe_simulation.src import landmark_filter as lf  # noqa: E402
from module3_mediapipe_simulation.src.angle_calculator import (  # noqa: E402
    AngleCalculator, OnlineButterworthFilter, OnlineMedianFilter,
    butterworth_lowpass_coefficients)
from module3_mediapipe_simulation.src.pose_detector import PoseDetector  # noqa: E402

OUT = Path(__file__).resolve().parent / "vision"
NAN = math.nan


def tok(value: Any) -> str:
    """One token; floats keep every bit."""
    if isinstance(value, (bool, np.bool_)):
        return str(int(value))
    if isinstance(value, (int, np.integer)):
        return str(int(value))
    return repr(float(value))


def line(*values: Any) -> str:
    return " ".join(v if isinstance(v, str) else tok(v) for v in values)


def write(name: str, header: str, lines: Iterable[str]) -> None:
    text = "".join(f"# {h}\n" for h in header.strip().splitlines()) + "\n".join(lines) + "\n"
    (OUT / name).write_text(text, encoding="ascii", newline="\n")
    print(f"{name}: {len(text)} bytes")


def angles() -> None:
    rng, calc, out = np.random.default_rng(10), AngleCalculator(), []
    points = [((0, 0), (0, 1), (0, 2)), ((0, 2), (0, 0), (2, 0)), ((-1, 0), (0, 0), (1, 1)),
              ((0, 0), (0, 0), (1, 0)), ((1, 0), (0, 0), (0, 0)), ((1, 0), (0, 0), (1, 0)),
              ((0, 5e-7), (0, 0), (1, 0)), ((0, 2e-6), (0, 0), (1, 0)),
              ((NAN, 0), (0, 0), (1, 0)), ((320.5, 100), (320.5, 240), (320.5, 400))]
    points += [tuple(map(tuple, rng.uniform(0, 1280, (3, 2)))) for _ in range(200)]
    for p in points:
        flat = [float(v) for xy in p for v in xy]
        out.append(line("angle", *flat, calc.compute_angle(*p), calc.compute_ankle_angle(*p)))

    t = np.cumsum(rng.uniform(0.02, 0.05, 40))
    a = rng.uniform(0, 120, 40)
    a[[7, 8, 20]] = NAN
    q = np.concatenate((rng.uniform(t[0] - 0.2, t[-1] + 0.2, 80), t[[0, 6, 7, 39]], [NAN]))
    cases = [(t, a, q), ([], [], [0.5, 1.5]), ([1.0], [5.0], [0.5, 1.0, 1.5]),
             ([0.0, 2.0, 1.0], [0.0, 1.0, 2.0], [0.5]), ([0.0, 1.0, 1.0], [0.0, 1.0, 2.0], [0.5]),
             ([0.0, NAN, 1.0], [0.0, 1.0, 2.0], [0.5]), ([0.0, 1.0], [0.0, 1.0], [])]
    for ct, ca, cq in cases:
        try:
            res, status = calc.interpolate_to_encoder_timestamps(
                np.array(ct), np.array(ca), np.array(cq)), 0
        except ValueError:
            res, status = np.full(len(cq), NAN), -1
        out.append(line("interp", len(ct), len(cq), status, *ct, *ca, *cq, *res))
    write("angles.txt", """angle hip.x hip.y knee.x knee.y ankle.x ankle.y knee_angle ankle_angle
interp n m status camera_t[n] camera_angle[n] query_t[m] expected[m]""", out)


def filters() -> None:
    rng, calc, out = np.random.default_rng(11), AngleCalculator(), []
    for fc, fs in ((6, 30), (3, 30), (1, 100), (14, 30), (14.999, 30), (0.2, 8), (0, 30),
                   (15, 30), (-1, 30), (NAN, 30)):
        try:
            b, a = butterworth_lowpass_coefficients(fc, fs)
            out.append(line("design", float(fc), float(fs), 0, *b, a[1], a[2]))
        except ValueError:
            out.append(line("design", float(fc), float(fs), -1, 0.0, 0.0, 0.0, 0.0, 0.0))

    signals: List[np.ndarray] = [np.array([])]
    signals += [40 + 30 * np.sin(np.arange(n) / 9) + rng.normal(0, 2, n)
                for n in (1, 5, 6, 7, 8, 9, 10, 11, 50)]
    holes = 40 + rng.normal(0, 3, 70)
    holes[[0, 12, 13, 20, 26, 34, 69]] = NAN  # runs of 11, 6, 5, 7 and 34 samples
    signals += [holes, np.full(12, NAN)]
    for x in signals:
        for fc, fs in ((6.0, 30.0), (3.0, 21.0)):
            y = calc.apply_butterworth_filter(x, fc, fs)
            out.append(line("zero_phase", fc, fs, len(x), *x, *y))

    def online(fc: float, fs: float, gap: int, ops: list) -> None:
        f, rec = OnlineButterworthFilter(fc, fs, 2, gap), []
        for op, v in ops:
            if op == "u":
                rec += [op, v, f.update(v)]
            elif op == "r":
                changed = f.set_sample_rate(v)
                rec += [op, v, changed, f.fs, f.effective_cutoff_hz]
            else:
                f.reset()
                rec += [op]
        out.append(line("online", fc, fs, gap, len(ops), *rec))

    walk = [("u", v) for v in 30 + np.cumsum(rng.normal(0, 2, 60))]
    gaps = list(walk)
    gaps[10:12] = [("u", NAN)] * 2
    gaps[25:30] = [("u", NAN)] * 5  # exactly the reset gap
    gaps[40:44] = [("u", NAN)] * 4
    gaps[50] = ("x", 0.0)
    online(6.0, 30.0, 5, gaps)
    online(3.0, 30.0, 3, gaps)
    rates = [("r", 26.0), ("r", 22.5), *walk[:10], ("r", 21.0), *walk[10:20], ("r", 10.0),
             ("r", 8.5), *walk[20:30], ("r", 3.0), ("r", 240.0), *walk[30:40], ("r", NAN),
             ("r", 0.0), ("r", -5.0), ("r", math.inf), *[("u", NAN)] * 5, ("r", 15.0),
             *walk[40:50], ("x", 0.0), ("r", 30.0), *walk[50:]]
    online(6.0, 30.0, 5, rates)
    online(3.0, 30.0, 5, rates)

    for window, gap in ((1, 5), (2, 5), (5, 5), (4, 3)):
        f = OnlineMedianFilter(window, gap)
        x = list(rng.normal(20, 5, 40))
        x[5], x[9:12], x[20:25] = 500.0, [NAN] * 3, [NAN] * 5
        x[30] = x[31] = x[32]
        out.append(line("median", window, gap, len(x), *[w for v in x for w in (v, f.update(v))]))

    for threshold in (0.8, 0.5):
        f = lf.SteadyReadout(threshold)
        x = [12.4, 12.6, 12.3, 12.7, 12.5, 12.9, 13.2, 13.6, NAN, 40.2, 0.5, 1.5, 2.5, -0.5, -3.5,
             math.inf, 7.0, *(30 + np.cumsum(rng.normal(0, 0.4, 40)))]
        out.append(line("steady", threshold, len(x), *[w for v in x for w in (v, f.update(v))]))
    write("filters.txt", """design cutoff fs status b0 b1 b2 a1 a2
zero_phase cutoff fs n x[n] expected[n]
online cutoff fs reset_gap n, then n operations:
  u value expected | r rate redesigned fs effective_cutoff | x (reset)
median window reset_gap n (value expected)[n]
steady threshold n (value expected)[n]""", out)


def visibility() -> None:
    rng, out = np.random.default_rng(12), []

    def gate(enter: float, exit_: float, ops: list) -> None:
        g, rec = lf.VisibilityGate(enter, exit_), []
        for group, values in ops:
            if values is None:
                g.reset(None if group < 0 else str(group))
                rec += [group, -1]
            else:
                rec += [group, len(values), *values, g.update(str(group), values)]
        out.append(line("gate", enter, exit_, len(ops), *rec))

    flicker = [(0, [0.9, s, 0.9]) for s in
               (0.55, 0.62, 0.58, 0.45, 0.52, 0.41, 0.39, 0.5, 0.59, 0.61, 0.4, 0.6,
                math.nextafter(0.4, 0), math.nextafter(0.6, 0), 0.6, 0.0, 1.0)]
    gate(0.6, 0.4, flicker)
    gate(0.6, 0.6, flicker)
    gate(0.6, 0.4, [(0, [0.7]), (1, [0.5]), (0, [0.5]), (0, None), (0, [0.5]), (2, []),
                    (0, [0.8]), (1, [0.8]), (-1, None), (0, [0.5]), (1, [0.5])])
    noisy = [(int(g), list(v)) for g, v in zip(rng.integers(0, 4, 200),
                                               rng.uniform(0.35, 0.9, (200, 3)))]
    gate(0.6, 0.4, noisy)

    def sides(margin: float, frames: int, scores: np.ndarray) -> None:
        det, rec = PoseDetector(side_switch_margin=margin, side_switch_frames=frames), []
        for s in scores:
            lms = [SimpleNamespace(x=0.0, y=0.0, visibility=0.0) for _ in range(33)]
            for index, v in zip((23, 25, 27, 24, 26, 28), s):
                lms[index].visibility = float(v)
            rec += [*map(float, s), int(det.select_camera_facing_side(lms) == "right")]
        out.append(line("side", margin, frames, len(scores), *rec))

    left, right, close = [0.9] * 3 + [0.3] * 3, [0.3] * 3 + [0.9] * 3, [0.7] * 3 + [0.8] * 3
    sides(0.15, 15, np.array([left] * 3 + [right] * 14 + [left] + [right] * 20 + [close] * 5
                             + [left] * 16))
    sides(0.1, 1, np.array([left, close, right, close, left]))
    sides(0.1, 0, np.array([right, left, right]))
    sides(0.15, 3, np.array([[0.5] * 6, *([right] * 2), close, *([right] * 3)]))
    drift = rng.uniform(0.3, 1.0, (150, 6))
    drift[60:110, 3:] += 0.3
    sides(0.15, 5, np.clip(drift, 0, 1))
    write("visibility.txt", """gate enter exit n, then n operations:
  group count scores[count] expected | group -1 (reset that group, group -1 = all)
side margin frames n (left hip knee ankle, right hip knee ankle, 0 = left 1 = right)[n]""", out)


def smoother() -> None:
    """Landmark smoothing: 3 landmarks per frame, jittery 30 FPS clock, gaps and lost persons."""
    rng, out = np.random.default_rng(13), []
    for params in ((1.0, 2.0, 1.0, 0.5), (0.5, 0.0, 2.0, 0.2)):
        s, t, rec, n = lf.LandmarkSmoother(*params), 0.0, [], 120
        base = rng.uniform(0.2, 0.8, (3, 3))
        for i in range(n):
            t += {40: 0.6, 70: 0.5, 90: 0.0}.get(i, float(rng.uniform(0.025, 0.045)))
            if i in (20, 21, 100):
                assert s.update(None, t) is None
                rec += [t, 0]
                continue
            base[:, 0] += 0.02 * math.sin(i / 8)
            p = base + rng.normal(0, 0.003, (3, 3))
            got = s.update([SimpleNamespace(x=a, y=b, z=c, visibility=0.7) for a, b, c in p], t)
            rec += [t, 3, *p.ravel(), *[v for o in got for v in (o.x, o.y, o.z)]]
        out.append(line("smooth", *params, n, *rec))
    write("landmark_filter.txt", """smooth min_cutoff beta d_cutoff reset_gap_s frames, then per frame:
  t count, and if count > 0: input (x y z)[count] expected (x y z)[count]
count 0 = no person in the frame""", out)


def _fake_drivers() -> Any:
    path = ROOT / "tests" / "module3_mediapipe_simulation" / "test_camera_controls.py"
    spec = importlib.util.spec_from_file_location("camera_control_tests", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class Traced:
    """Records every call the policy makes on a simulated driver."""

    def __init__(self, driver: Any, fail_reads: Iterable[int] = ()) -> None:
        self.d, self.log, self.fail, self.reads = driver, [], set(fail_reads), 0

    def get(self, prop: int) -> float:
        value = self.d.get(prop)
        self.log.append(line("G", prop, value))
        return value

    def set(self, prop: int, value: float) -> bool:
        ok = self.d.set(prop, value)
        self.log.append(line("S", prop, float(value), ok))
        return ok

    def read(self) -> Any:
        self.reads += 1
        ok, frame = self.d.read()
        if self.reads in self.fail or -1 in self.fail:
            self.log.append("R 0 0 0 0")
            return False, None
        means = [float(frame[::4, ::4, i].mean()) for i in range(3)]
        self.log.append(line("R", 1, *means))
        return ok, frame

    def clock(self) -> float:
        self.log.append(line("C", self.d.clock()))
        return self.d.clock()


def camera_policy() -> None:
    sim, out = _fake_drivers(), []
    fast = dict(settle_s=0.3, step_s=0.1, verify_s=0.3)
    auto = dict(white_balance="auto", focus="auto")

    def run(driver: Any, fail_reads: Iterable[int] = (), **kw: Any) -> None:
        s, cap = cc.ControlSettings(**{**fast, **kw}), Traced(driver, fail_reads)
        report = cc.apply_controls(cap, s, cap.clock)
        out.append(line("case", *[v for x in (s.exposure, s.white_balance, s.focus)
                                  for v in ((x, 0.0) if isinstance(x, str) else ("value", x))],
                        s.settle_s, s.step_s, s.measure_frames, s.verify_s))
        for name in ("exposure", "white_balance", "focus"):
            r = report.results[name]
            out.append(line("result", r.mode, name in report.changed, r.value is not None,
                            0.0 if r.value is None else r.value) + f" |{r.detail}")
        out.append(f"summary |{report.summary()}")
        applied = len(cap.log)
        cc.restore_auto(cap, report)
        out.extend([line("trace", applied, len(cap.log)), *cap.log])

    d = sim.FakeDriver
    run(d(true_exposure=-11.0))
    run(d(true_exposure=-11.0), settle_s=1.5, step_s=0.35, verify_s=1.0)  # the real timings
    run(d(true_exposure=-9.0, reported_exposure=-6.0))
    run(d(true_exposure=-3.0, reported_exposure=-6.0))
    run(d(exposure_supported=False))
    run(d(true_wb=6500.0, reported_wb=4500.0), exposure="auto")
    run(d(wb_supported=False))
    run(d(focus_supported=True))
    run(d(focus_supported=True), focus=25.0, exposure="auto", white_balance="auto")
    run(d(), exposure=-7.0, **auto)
    run(d(exposure_supported=False), exposure=-7.0, **auto)
    run(d(), exposure="auto", white_balance=5200.0, focus="auto")
    run(d(wb_supported=False), exposure="auto", white_balance=5200.0, focus="auto")
    run(d(), exposure="auto", **auto)
    run(d(auto_brightness=5.0))
    run(d(auto_brightness=5.0, wb_supported=False), focus="auto")
    run(sim.LateWhiteDriver(), verify_s=1.0, **auto)
    run(d(), fail_reads=[-1])
    run(d(), fail_reads=[2, 11, 12, 13, 30, 31, 32, 33, 50])
    write("camera_policy.txt", """Every call the policy makes on a simulated webcam, in order.
case (setting value)[exposure, white_balance, focus] settle_s step_s measure_frames verify_s
result mode changed has_value value |detail     (exposure, white_balance, focus)
summary |text
trace n total: n calls of apply_controls, then restore_auto up to total calls
  G prop value | S prop value accepted | R ok blue green red | C time""", out)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for generate in (angles, filters, visibility, smoother, camera_policy):
        generate()
