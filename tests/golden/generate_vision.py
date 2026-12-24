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
import json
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
from module3_mediapipe_simulation.src import live_pipeline as lp  # noqa: E402
from module3_mediapipe_simulation.src import side_panel as sp  # noqa: E402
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


SIDES = {"": -1, "auto": -1, "left": 0, "right": 1}
LEG = (23, 24, 25, 26, 27, 28, 31, 32)  # hips, knees, ankles, toes


def leg_analysis() -> None:
    """Walking legs with fading visibilities, lost persons and points on top of each other."""
    rng, out = np.random.default_rng(15), []
    for side, threshold, smooth in (("auto", 0.6, True), ("left", 0.6, False),
                                    ("right", 0.1, True)):
        det, calc, rec, n = PoseDetector(), AngleCalculator(), [], 120
        base, vis = rng.uniform(0.2, 0.8, (8, 2)), rng.uniform(0.4, 1.0, 8)
        for i in range(n):
            if i in (30, 31, 80):
                assert lp.analyze_landmarks(None, det, calc, 1280, 720, side, threshold) is None
                rec.append(0)
                continue
            base += rng.normal(0, 0.01, (8, 2))
            vis = np.clip(vis + rng.normal(0, 0.08, 8), 0.0, 1.0)
            lms = [SimpleNamespace(x=0.5, y=0.5, z=0.0, visibility=0.2) for _ in range(33)]
            for k, index in enumerate(LEG):
                lms[index] = SimpleNamespace(x=float(base[k, 0]), y=float(base[k, 1]), z=0.0,
                                             visibility=float(vis[k]))
            if i % 17 == 0:
                lms[25] = lms[27] = SimpleNamespace(x=0.5, y=0.5, z=0.0, visibility=0.9)
            soft = None
            if smooth:
                soft = [SimpleNamespace(x=p.x + 0.01, y=p.y * 0.99, z=0.0,
                                        visibility=p.visibility) for p in lms]
            r = lp.analyze_landmarks(lms, det, calc, 1280, 720, side, threshold, soft)
            rec += [1, *[v for k in LEG for v in (lms[k].x, lms[k].y, lms[k].visibility)],
                    SIDES[r.side], r.visibility, r.valid, r.ankle_valid, r.angle_deg,
                    r.ankle_deg, r.angle_smoothed_deg, r.ankle_smoothed_deg,
                    *[v for k in ("hip", "knee", "ankle", "foot") for v in r.pixels[k]]]
        out.append(line("leg", SIDES[side], threshold, smooth, n, *rec))
    write("leg_analysis.txt", """leg side(-1 = auto) threshold smoothed frames, then per frame:
  0 = nobody | 1 (x y visibility)[left and right hip, knee, ankle, toe]
  side visibility valid ankle_valid knee ankle knee_smoothed ankle_smoothed
  (x y)[hip knee ankle foot]
size 1280 x 720; smoothed landmarks = (x + 0.01, y * 0.99)""", out)


def display() -> None:
    rng, out = np.random.default_rng(16), []
    for cutoff, fs, median, min_cutoff, beta in (
            (0.0, 30.0, 1, 0.2, 0.05), (6.0, 30.0, 1, 0.2, 0.05), (3.0, 21.0, 5, 0.0, 0.05),
            (6.0, 10.0, 3, 0.5, 0.1), (6.0, 240.0, 1, 0.0, 0.05), (0.0, 0.0, 1, 0.0, 0.0)):
        s, meter, t, rec, n = lp.DisplaySmoother(cutoff, fs, median, min_cutoff, beta), \
            lp.RateMeter(), 0.0, [], 150
        for i in range(n):
            t += {50: 0.6, 100: 0.5}.get(i, float(rng.uniform(0.03, 0.05 if i < 75 else 0.09)))
            value = NAN if i in (0, 20, 21, 90, 91, 92, 93, 94) else \
                float(40 + 30 * math.sin(i / 12) + rng.normal(0, 1))
            rate = meter.tick(t)
            changed = s.set_rate(rate) if meter.ready else False
            rec += [t, value, rate, meter.ready, changed, s(value, t)]
        out.append(line("display", cutoff, fs, median, min_cutoff, beta, n, *rec))
    s = lp.DisplaySmoother(3.0, 30.0, 5)
    values = [45.0] * 8 + [100.0, NAN] + [50.0] * 8
    out.append(line("clockless", 3.0, 30.0, 5, len(values), *[w for v in values
                                                              for w in (v, s(v))]))
    s = lp.DisplaySmoother(0.0, 30.0, 1, 0.2, 0.05)
    out.append(line("clockless", 0.0, 30.0, 1, len(values), *[w for v in values
                                                              for w in (v, s(v))]))
    write("display.txt", """display cutoff fs median min_cutoff beta frames, then per frame:
  t value rate ready redesigned expected
clockless cutoff fs median n (value expected)[n]
  no times given; without a low-pass the angle filter is on (0.2, 0.05)""", out)


def panel() -> None:
    rng, out = np.random.default_rng(17), []
    state, rec, n, t = sp.PanelState(), [], 700, 0.0
    for i in range(n):
        t += float(rng.uniform(0.01, 0.05))
        side = "" if i % 41 == 0 else "left" if 300 <= i < 500 else "right"
        angle = NAN if side == "" or i % 23 == 0 else float(rng.uniform(-5, 160))
        direction = [None, 1, -1][int(rng.integers(0, 3))]
        if i == 200:
            state.reset_range()
        state.update(t, angle, side=side, direction=direction, shown=0.0, ankle_shown=0.0)
        rec += [t, angle, SIDES[side], direction or 0, state.min_angle, state.max_angle,
                state.rom, state.valid_ratio, len(state.history), state.history[0][0],
                SIDES[state.leg], state.direction, state.last_valid_angle]
    out.append(line("panel", n, *rec))
    for _ in range(40):
        hip, knee, ankle = (tuple(map(float, p)) for p in rng.uniform(0, 400, (3, 2)))
        if _ < 8:  # almost straight
            hip, ankle = (knee[0], knee[1] - 100), (knee[0] + _ * 1.5, knee[1] + 100)
        out.append(line("direction", *hip, *knee, *ankle, sp.leg_direction(
            {"hip": hip, "knee": knee, "ankle": ankle}) or 0))
    for angle in (0.0, 12.5, 90.0, 147.0, 180.0):
        for direction in (1, -1):
            p = sp.leg_points(angle, (180.0, 265.0), 95.0, 105.0, direction)
            out.append(line("points", angle, direction,
                            *[v for k in ("hip", "knee", "ankle", "toe") for v in p[k]]))
    write("panel.txt", """panel frames, then per frame (Min / Max reset before frame 200):
  t angle side direction, then min max rom valid_ratio count oldest_t leg direction last_valid
direction hip knee ankle expected
points angle direction (x y)[hip knee ankle toe], knee at (180, 265), thigh 95, shank 105""", out)


class _RunCamera:
    """What build_run_metadata() asks the camera."""

    backend_name, width, height, fps, frames_skipped = "DSHOW", 640, 480, 29.97003, 12

    def control_summary(self) -> Any:
        return cc.ControlReport({
            "exposure": cc.ControlResult("locked", -6.0, "value reported by auto-exposure"),
            "white_balance": cc.ControlResult("unsupported", None,
                                              "driver has no white balance control"),
            "focus": cc.ControlResult("auto")}).as_dict()


def run_log() -> None:
    rng, out = np.random.default_rng(18), []
    for value in (0.0, 1.0, -6.0, 0.1, 0.05, 29.97, 1 / 3, 1e-4, 1.5e-5, 123456789.0, 1e15, 1e16,
                  2.5e22, 5e-324, 1.7976931348623157e308, 0.30000000000000004, 100.0, 4500.0):
        out.append(f"number {tok(value)} |{json.dumps(value)}")
    for i in range(30):
        leg, v = None, [float(x) for x in rng.uniform(-20, 160, 16)]
        if i % 5:
            leg = lp.FrameAnalysis(
                side="left" if i % 2 else "right", visibility=v[0] / 160, angle_deg=v[1],
                valid=i % 3 > 0, pixels={}, ankle_deg=v[2] if i % 4 else NAN,
                ankle_valid=i % 4 > 0, angle_smoothed_deg=v[3],
                landmark_visibility={"hip": v[4] / 160, "knee": v[5] / 160, "ankle": v[6] / 160})
        timing = lp.FrameTiming(*v[7:13]) if i % 7 else None
        filtered = v[13] if i % 6 else NAN
        row = lp._csv_row(i / 29.7, i, leg, leg.angle_deg if leg else NAN, filtered, v[14], timing)
        out.append(line("csv", i / 29.7, i, filtered, v[14], int(leg is not None), *v[:7],
                        i % 2, int(i % 3 > 0), int(i % 4 > 0), int(timing is not None), *v[7:13])
                   + " |" + ",".join(map(str, row)))
    out.append("header |" + ",".join(lp.CSV_COLUMNS))
    write("run_log.txt", """number value |JSON text
csv t frame filtered ankle_filtered has_leg v0..v6 is_left valid ankle_valid has_timing timing[6] |row
  v: visibility * 160, knee, ankle (missing if not ankle_valid), knee smoothed,
  visibility of hip, knee, ankle * 160
header |first line""", out)

    parse = lp.build_arg_parser().parse_args
    first = parse(["--camera", "2", "--csv", "x.csv", "--exposure", "-6", "--note",
                   'lab "A", ışık 3 m \\ 😀\t.'])
    second = parse(["--video", "klasör/a.mp4", "--timestamps", "a.csv", "--side", "left",
                    "--no-display", "--no-landmark-smoothing", "--angle-min-cutoff", "0",
                    "--cutoff", "6", "--median", "5", "--rotate", "180", "--record", "b.mp4"])
    plain = SimpleNamespace(backend_name="FFMPEG", width=1280, height=720, fps=21.4)
    for name, args, camera in (("run_info_1.json", first, _RunCamera()),
                               ("run_info_2.json", second, plain)):
        meta = lp.build_run_metadata(args, camera, Path("models/pose_landmarker_full.task"),
                                     1176, 54.98765, "2026-12-15T10:00:00+03:00")
        del meta["versions"]  # not the same in Python and C
        (OUT / name).write_text(json.dumps(meta, indent=2) + "\n", encoding="ascii", newline="\n")


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for generate in (angles, filters, visibility, smoother, camera_policy, leg_analysis, display,
                     panel, run_log):
        generate()
