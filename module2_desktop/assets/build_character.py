"""
@file build_character.py
@brief Builds the figure of the 3D view from nothing: character.blend and character.kgm.

Run:  blender -b --factory-startup -P build_character.py

A neutral grey adult in the style of an anatomy mannequin. The large forms are tables of
cross-sections (anthropometric proportions for a stature of 1.75 m), joined as one implicit
volume; muscles, bones and tendons are sculpted into it with clay and crease strokes; the
surface is then meshed as one closed skin, reduced, weighted and written. Nothing is loaded
from outside: no scan, no library, no add-on data.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

from __future__ import annotations

import math
import os
import struct
import sys
import time
from dataclasses import dataclass
from typing import Callable, Sequence

import bpy
import numpy as np
import openvdb
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

HERE = os.path.dirname(os.path.abspath(__file__))
Array = np.ndarray

# ---------------------------------------------------------------------------
# Skeleton (left side; the right side is the mirror image)
# ---------------------------------------------------------------------------
ARM_TILT = math.radians(9.0)
ARM_DIR = np.array([math.sin(ARM_TILT), -math.cos(ARM_TILT), 0.0])
SHOULDER = np.array([0.186, 1.420, -0.022])
ELBOW = SHOULDER + 0.298 * ARM_DIR
WRIST = SHOULDER + 0.550 * ARM_DIR
LEG_X = 0.092
HIP_Y, KNEE_Y, ANKLE_Y = 0.925, 0.500, 0.080

JOINTS: list[tuple[str, int, tuple[float, float, float]]] = [
    ("pelvis", -1, (0.0, 0.965, 0.0)),
    ("spine", 0, (0.0, 1.060, -0.030)),
    ("chest", 1, (0.0, 1.215, -0.035)),
    ("neck", 2, (0.0, 1.470, -0.035)),
    ("head", 3, (0.0, 1.588, 0.000)),
    ("thigh_l", 0, (LEG_X, HIP_Y, 0.0)),
    ("shank_l", 5, (LEG_X, KNEE_Y, 0.0)),
    ("foot_l", 6, (LEG_X, ANKLE_Y, 0.0)),
    ("toe_l", 7, (LEG_X, 0.030, 0.145)),
    ("thigh_r", 0, (-LEG_X, HIP_Y, 0.0)),
    ("shank_r", 9, (-LEG_X, KNEE_Y, 0.0)),
    ("foot_r", 10, (-LEG_X, ANKLE_Y, 0.0)),
    ("toe_r", 11, (-LEG_X, 0.030, 0.145)),
    ("upper_arm_l", 2, tuple(SHOULDER)),
    ("forearm_l", 13, tuple(ELBOW)),
    ("hand_l", 14, tuple(WRIST)),
    ("upper_arm_r", 2, (-SHOULDER[0], SHOULDER[1], SHOULDER[2])),
    ("forearm_r", 16, (-ELBOW[0], ELBOW[1], ELBOW[2])),
    ("hand_r", 17, (-WRIST[0], WRIST[1], WRIST[2])),
]
J = {name: i for i, (name, _, _) in enumerate(JOINTS)}
MIRROR_JOINT = np.array(
    [J[n[:-2] + "_r"] if n.endswith("_l") else J[n[:-2] + "_l"] if n.endswith("_r") else i
     for i, (n, _, _) in enumerate(JOINTS)])

# name, sRGB, roughness
MATERIALS: list[tuple[str, tuple[float, float, float], float]] = [
    ("body", (0.663, 0.686, 0.706), 0.80),
]


# ---------------------------------------------------------------------------
# Small maths
# ---------------------------------------------------------------------------
def smoothstep(a: float, b: float, x: Array) -> Array:
    """0 below a, 1 above b, smooth in between (a > b turns the direction)."""
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def spline(xs: Sequence[float], ys: Sequence[float], x: Array) -> Array:
    """Monotone cubic (Fritsch-Carlson) through the points; constant outside."""
    xk, yk = np.asarray(xs, float), np.asarray(ys, float)
    if xk[0] > xk[-1]:
        xk, yk = xk[::-1], yk[::-1]
    h = np.diff(xk)
    s = np.diff(yk) / h
    m = np.zeros_like(yk)
    w1, w2 = 2 * h[1:] + h[:-1], h[1:] + 2 * h[:-1]
    same = s[:-1] * s[1:] > 0
    with np.errstate(divide="ignore", invalid="ignore"):
        m[1:-1] = np.where(same, (w1 + w2) / (w1 / s[:-1] + w2 / s[1:]), 0.0)
    m[0], m[-1] = s[0], s[-1]
    q = np.clip(np.asarray(x, float), xk[0], xk[-1])
    i = np.clip(np.searchsorted(xk, q, side="right") - 1, 0, len(h) - 1)
    t = (q - xk[i]) / h[i]
    t2, t3 = t * t, t * t * t
    return ((2 * t3 - 3 * t2 + 1) * yk[i] + (t3 - 2 * t2 + t) * h[i] * m[i]
            + (-2 * t3 + 3 * t2) * yk[i + 1] + (t3 - t2) * h[i] * m[i + 1])


def smooth_curve(points: Sequence[Sequence[float]], n: int) -> Array:
    """Centripetal-like Catmull-Rom curve through points of any dimension."""
    p = np.asarray(points, float)
    p = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    out = []
    segs = len(p) - 3
    for u in np.linspace(0, segs, n):
        i = min(int(u), segs - 1)
        t = u - i
        a, b, c, d = p[i:i + 4]
        out.append(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t
                          + (3 * b - a - 3 * c + d) * t ** 3))
    return np.array(out)


def smin(a: Array, b: Array, k: float) -> Array:
    """Smooth union of two distances."""
    h = np.maximum(k - np.abs(a - b), 0.0) / k
    return np.minimum(a, b) - h * h * h * k / 6.0


def smax(a: Array, b: Array, k: float) -> Array:
    """Smooth intersection of two distances."""
    return -smin(-a, -b, k)


def ellipsoid(p: tuple[Array, Array, Array], c: Sequence[float], r: Sequence[float]) -> Array:
    """Approximate distance to an axis-parallel ellipsoid."""
    q = [(p[i] - c[i]) for i in range(3)]
    k0 = np.sqrt(sum((q[i] / r[i]) ** 2 for i in range(3)))
    k1 = np.sqrt(sum((q[i] / (r[i] * r[i])) ** 2 for i in range(3)))
    return k0 * (k0 - 1.0) / np.maximum(k1, 1e-9)


def cone(p: tuple[Array, Array, Array], a: Sequence[float], b: Sequence[float],
         ra: float, rb: float) -> Array:
    """Distance to a capsule whose radius changes from ra to rb."""
    ba = [b[i] - a[i] for i in range(3)]
    pa = [p[i] - a[i] for i in range(3)]
    t = np.clip(sum(pa[i] * ba[i] for i in range(3)) / sum(v * v for v in ba), 0.0, 1.0)
    return np.sqrt(sum((pa[i] - ba[i] * t) ** 2 for i in range(3))) - (ra + (rb - ra) * t)


def tube(p: tuple[Array, Array, Array], pts: Array, radii: Sequence[float], n: int = 0,
         k: float = 0.0) -> Array:
    """Distance to a tube along a curve; radii are spread evenly over it."""
    c = smooth_curve(pts, n) if n else np.asarray(pts, float)
    r = np.interp(np.linspace(0, 1, len(c)), np.linspace(0, 1, len(radii)), radii)
    d = None
    for i in range(len(c) - 1):
        e = cone(p, c[i], c[i + 1], r[i], r[i + 1])
        d = e if d is None else (np.minimum(d, e) if k <= 0 else smin(d, e, k))
    return d


def blob(p: tuple[Array, Array, Array], c: Sequence[float], s: Sequence[float] | float,
         amount: float) -> Array:
    """Clay brush dab for a distance field: positive amount adds material."""
    s3 = (s, s, s) if np.isscalar(s) else s
    return -amount * np.exp(-0.5 * sum(((p[i] - c[i]) / s3[i]) ** 2 for i in range(3)))


# ---------------------------------------------------------------------------
# Meshes
# ---------------------------------------------------------------------------
def face_normals(v: Array, f: Array) -> Array:
    """Normals with the length of twice the area."""
    return np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])


def vertex_normals(v: Array, f: Array) -> Array:
    """Area-weighted unit normals."""
    fn = face_normals(v, f)
    n = np.zeros_like(v)
    for k in range(3):
        for a in range(3):
            n[:, a] += np.bincount(f[:, k], fn[:, a], len(v))
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def edge_smooth(v: Array, f: Array, steps: int, amount: float = 0.5,
                mask: Array | None = None, taubin: bool = True) -> Array:
    """Smooth brush over the whole mesh (Taubin, keeps the volume)."""
    e = np.unique(np.sort(np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1), axis=0)
    cnt = np.bincount(e.ravel(), minlength=len(v)).astype(float)
    m = 1.0 if mask is None else mask[:, None]
    v = v.copy()
    for s in range(steps * (2 if taubin else 1)):
        k = amount if s % 2 == 0 or not taubin else -amount * 1.04
        acc = np.zeros_like(v)
        for a in range(3):
            acc[:, a] = (np.bincount(e[:, 0], v[e[:, 1], a], len(v))
                         + np.bincount(e[:, 1], v[e[:, 0], a], len(v)))
        v += m * k * (acc / np.maximum(cnt, 1)[:, None] - v)
    return v


def to_object(name: str, v: Array, f: Array) -> bpy.types.Object:
    """New Blender object from triangles (or quads)."""
    me = bpy.data.meshes.new(name)
    k = f.shape[1]
    me.vertices.add(len(v))
    me.vertices.foreach_set("co", v.astype(np.float32).ravel())
    me.loops.add(f.size)
    me.loops.foreach_set("vertex_index", f.astype(np.int32).ravel())
    me.polygons.add(len(f))
    me.polygons.foreach_set("loop_start", np.arange(0, f.size, k, dtype=np.int32))
    me.update(calc_edges=True)
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def from_object(ob: bpy.types.Object) -> tuple[Array, Array]:
    """Vertices and triangles of an object with its modifiers."""
    dg = bpy.context.evaluated_depsgraph_get()
    ev = ob.evaluated_get(dg)
    me = ev.to_mesh()
    v = np.empty(len(me.vertices) * 3, np.float32)
    me.vertices.foreach_get("co", v)
    me.calc_loop_triangles()
    f = np.empty(len(me.loop_triangles) * 3, np.int32)
    me.loop_triangles.foreach_get("vertices", f)
    ev.to_mesh_clear()
    return v.reshape(-1, 3).astype(float), f.reshape(-1, 3).astype(np.int64)


def drop(ob: bpy.types.Object) -> None:
    """Removes an object and its mesh."""
    me = ob.data
    bpy.data.objects.remove(ob)
    bpy.data.meshes.remove(me)


def reduce_mesh(v: Array, f: Array, triangles: int, keep: Array) -> tuple[Array, Array]:
    """Edge collapse down to a triangle count. keep: 0..1 per vertex, 1 = most detail."""
    ob = to_object("reduce", v, f)
    mod = ob.modifiers.new("d", "DECIMATE")
    mod.ratio = min(1.0, triangles / len(f))
    vg = ob.vertex_groups.new(name="k")
    level = np.round((1.0 - keep) * 20).astype(int)
    for q in range(21):
        idx = np.nonzero(level == q)[0]
        if len(idx):
            vg.add(idx.tolist(), q / 20.0, "REPLACE")
    mod.vertex_group = "k"
    mod.vertex_group_factor = 1.0
    lv, lf = from_object(ob)
    drop(ob)
    return lv, lf


def transfer(v: Array, n: Array, shade: Array, target: Array) -> tuple[Array, Array]:
    """Normal and shade of the nearest dense vertices (inverse distance of three)."""
    kd = KDTree(len(v))
    for i, p in enumerate(v):
        kd.insert(p, i)
    kd.balance()
    out, dark = np.zeros_like(target), np.zeros(len(target))
    for i, p in enumerate(target):
        total = 0.0
        for _, j, d in kd.find_n(p, 3):
            q = 1.0 / (d + 0.02)
            out[i] += n[j] * q
            dark[i] += shade[j] * q
            total += q
        dark[i] /= total
    return out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-12), dark


def clean(f: Array) -> bool:
    """True if no edge is used twice in the same direction."""
    e = np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    return len(np.unique(e[:, 0] * (int(f.max()) + 1) + e[:, 1])) == len(e)


def boundary(f: Array) -> Array:
    """Vertices on open edges."""
    e = np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    top = int(f.max()) + 1
    single = ~np.isin(e[:, 0] * top + e[:, 1], e[:, 1] * top + e[:, 0])
    return np.unique(e[single])


def largest_piece(v: Array, f: Array) -> tuple[Array, Array]:
    """Drops everything that is not connected to the biggest piece."""
    lab = np.arange(len(v))
    e = np.vstack([f[:, [0, 1]], f[:, [1, 2]]])
    while True:
        m = np.minimum(lab[e[:, 0]], lab[e[:, 1]])
        new = lab.copy()
        np.minimum.at(new, e[:, 0], m)
        np.minimum.at(new, e[:, 1], m)
        new = new[new]
        if (new == lab).all():
            break
        lab = new
    best = np.bincount(lab[f[:, 0]]).argmax()
    return compact(v, f[lab[f[:, 0]] == best])[:2]


def compact(v: Array, f: Array) -> tuple[Array, Array, Array]:
    """Removes unused vertices; also returns the old index of each vertex."""
    used = np.unique(f)
    m = np.full(len(v), -1, np.int64)
    m[used] = np.arange(len(used))
    return v[used], m[f], used


def split_along(s: Array, f: Array, attrs: list[Array]
                ) -> tuple[Array, list[Array], Array, Array]:
    """Cuts triangles along the line s = 0.

    Returns the faces, the attributes with the new vertices, a flag per face (s < 0) and
    the face each one came from.
    """
    s = np.where(np.abs(s) < 1e-7, 1e-7, s)
    neg = s < 0
    e = np.sort(np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1)
    e = np.unique(e[neg[e[:, 0]] != neg[e[:, 1]]], axis=0)
    t = np.clip(s[e[:, 0]] / (s[e[:, 0]] - s[e[:, 1]]), 0.04, 0.96)
    base = len(s)
    ids = {(int(a), int(b)): base + i for i, (a, b) in enumerate(e)}
    out = []
    for a in attrs:
        tt = t.reshape((-1,) + (1,) * (a.ndim - 1))
        out.append(np.concatenate([a, a[e[:, 0]] * (1 - tt) + a[e[:, 1]] * tt]))
    cnt = neg[f].sum(1)
    whole = np.nonzero((cnt == 0) | (cnt == 3))[0]
    faces, flags, source = [f[whole]], [cnt[whole] == 3], [whole]
    cut, side, src = [], [], []
    for i in np.nonzero((cnt == 1) | (cnt == 2))[0]:
        tri = f[i]
        k = [q for q in range(3) if neg[tri[q]] == (cnt[i] == 1)][0]
        a, b, c = (int(tri[k]), int(tri[(k + 1) % 3]), int(tri[(k + 2) % 3]))
        ab, ac = ids[min(a, b), max(a, b)], ids[min(a, c), max(a, c)]
        cut += [(a, ab, ac), (ab, b, c), (ab, c, ac)]
        side += [bool(neg[a]), not neg[a], not neg[a]]
        src += [i, i, i]
    if cut:
        faces.append(np.array(cut))
        flags.append(np.array(side))
        source.append(np.array(src))
    return np.vstack(faces), out, np.concatenate(flags), np.concatenate(source)


# ---------------------------------------------------------------------------
# Cross-section tables: superellipse with its own extent to the front, back and sides
# ---------------------------------------------------------------------------
class Loft:
    """Stack of sections. A row is (height, front, back, centre, side_plus, side_minus,
    exponent); front, back and centre are coordinates, the sides are half widths.

    The extents are interpolated as squares, so a row of zero size closes the stack with a
    round pole.
    """

    def __init__(self, rows: Sequence[Sequence[float]]) -> None:
        t = np.array(rows, float)
        self.h, self.centre, self.power = t[:, 0], t[:, 3], t[:, 6]
        self.lo, self.hi = float(self.h.min()), float(self.h.max())
        parts = (t[:, 1] - t[:, 3], t[:, 3] - t[:, 2], t[:, 4], t[:, 5])
        self.square = [np.maximum(a, 0.0) ** 2 for a in parts]

    def extents(self, h: Array) -> list[Array]:
        """Front, back and the two side extents at a height."""
        return [np.sqrt(np.maximum(spline(self.h, q, h), 1e-4 * q.max())) for q in self.square]

    def __call__(self, x: Array, h: Array, z: Array) -> Array:
        """Distance (first order) of the points to the surface."""
        ext = self.extents(h)
        lower, upper = self.extents(h - 0.2), self.extents(h + 0.2)
        rate = [(b - a) / 0.4 / e for a, b, e in zip(lower, upper, ext)]
        n = spline(self.h, self.power, h)
        dz = z - spline(self.h, self.centre, h)
        a = np.where(dz > 0, ext[0], ext[1])
        b = np.where(x > 0, ext[2], ext[3])
        qx, qz = np.abs(x) / b, np.abs(dz) / a
        rho = (qx ** n + qz ** n + 1e-9) ** (1.0 / n)
        r2 = np.maximum(qx * qx + qz * qz, 1e-9)
        grad = ((qx / b) ** 2 + (qz / a) ** 2) / r2
        slope = (qx * qx * np.where(x > 0, rate[2], rate[3])
                 + qz * qz * np.where(dz > 0, rate[0], rate[1])) / np.sqrt(r2)
        grad = grad + np.minimum(slope * slope, 3.0 * grad)
        d = (rho - 1.0) / np.maximum(np.sqrt(grad), 1e-6)
        return np.maximum(d, np.maximum(self.lo - h, h - self.hi))


Points = tuple[Array, Array, Array]
Stroke = tuple[Sequence[Sequence[float]], float, float, float]

# ---------------------------------------------------------------------------
# Large forms. Everything from here on is in centimetres.
# Trunk: height, front, back, centre, side, side, exponent
# ---------------------------------------------------------------------------
TRUNK = Loft([
    (80.6, 0.0, 0.0, -0.6, 0.0, 0.0, 2.1), (81.6, 4.6, -6.8, -0.6, 10.5, 10.5, 2.1),
    (84.0, 7.4, -11.0, -0.6, 15.6, 15.6, 2.2), (87.0, 8.6, -12.6, -0.6, 16.9, 16.9, 2.3),
    (90.0, 9.1, -13.0, -0.6, 17.3, 17.3, 2.3), (95.0, 9.5, -12.2, -0.6, 16.7, 16.7, 2.3),
    (100.0, 10.0, -10.3, -0.6, 15.5, 15.5, 2.3), (106.0, 10.2, -8.7, -0.6, 14.2, 14.2, 2.3),
    (112.0, 10.2, -8.5, -0.7, 13.7, 13.7, 2.3), (118.0, 10.6, -9.5, -0.9, 14.0, 14.0, 2.3),
    (125.0, 11.25, -11.1, -1.0, 14.8, 14.8, 2.35), (131.0, 11.5, -12.1, -1.2, 15.4, 15.4, 2.4),
    (136.0, 10.7, -12.5, -1.6, 15.5, 15.5, 2.35), (140.0, 8.4, -12.3, -2.2, 14.8, 14.8, 2.25),
    (143.5, 5.4, -11.3, -3.0, 12.6, 12.6, 2.1), (146.5, 3.2, -9.5, -3.2, 8.6, 8.6, 2.0),
    (150.0, 2.2, -7.2, -2.8, 4.8, 4.8, 2.0), (152.5, -2.4, -2.4, -2.4, 0.0, 0.0, 2.0),
])
# Leg around its axis (x = 9.2): height, front, back, centre, outside, inside, exponent
LEG = Loft([
    (97.0, 6.0, -7.0, 0.0, 6.0, 6.0, 2.1), (92.0, 7.9, -9.0, 0.0, 7.7, 7.7, 2.1),
    (86.0, 8.6, -9.4, 0.0, 8.2, 8.0, 2.1), (81.5, 8.9, -9.1, 0.0, 8.3, 8.0, 2.1),
    (76.5, 8.95, -8.7, 0.0, 8.2, 7.5, 2.1), (70.5, 8.75, -8.0, 0.0, 7.8, 6.8, 2.1),
    (64.5, 8.15, -7.2, 0.0, 7.1, 6.1, 2.1), (59.5, 7.3, -6.55, 0.0, 6.3, 5.7, 2.1),
    (55.5, 6.55, -6.05, 0.0, 5.7, 5.55, 2.15), (53.0, 6.25, -5.75, 0.0, 5.5, 5.55, 2.2),
    (51.0, 6.2, -5.45, 0.0, 5.4, 5.5, 2.25), (49.0, 5.95, -5.35, 0.0, 5.3, 5.35, 2.25),
    (47.0, 5.5, -5.5, 0.0, 5.2, 5.1, 2.2), (45.0, 5.2, -6.0, 0.0, 5.2, 5.0, 2.1),
    (41.5, 4.8, -7.1, 0.0, 5.4, 5.1, 2.05), (37.5, 4.45, -7.8, 0.0, 5.5, 5.3, 2.05),
    (34.0, 4.2, -7.7, 0.0, 5.2, 5.1, 2.05), (30.0, 3.95, -6.9, 0.0, 4.7, 4.5, 2.05),
    (25.5, 3.7, -5.8, 0.0, 4.1, 3.9, 2.05), (21.0, 3.5, -4.9, 0.0, 3.55, 3.3, 2.05),
    (16.5, 3.45, -4.3, 0.0, 3.1, 2.95, 2.05), (12.5, 3.7, -4.05, 0.0, 3.0, 2.95, 2.05),
    (9.5, 4.3, -4.2, 0.0, 3.1, 3.1, 2.1), (6.5, 4.8, -4.6, 0.0, 3.0, 3.0, 2.1),
    (4.0, 0.0, 0.0, 0.0, 0.0, 0.0, 2.1),
])
# Foot along its length: z, top, bottom, centre height, outside, inside, exponent
FOOT = Loft([
    (-5.9, 2.9, 2.9, 2.9, 0.0, 0.0, 2.1), (-5.4, 4.7, 0.9, 2.7, 1.5, 1.5, 2.1),
    (-4.2, 6.2, -0.1, 2.6, 2.5, 2.5, 2.2), (-2.0, 7.4, -0.3, 2.6, 3.0, 3.05, 2.3),
    (1.0, 8.4, -0.3, 2.6, 3.15, 3.2, 2.3), (4.0, 8.4, -0.2, 2.4, 3.3, 3.25, 2.2),
    (7.0, 7.35, -0.2, 2.1, 3.7, 3.5, 2.15), (10.0, 5.95, -0.2, 1.8, 4.2, 4.0, 2.1),
    (13.0, 4.45, -0.3, 1.5, 4.65, 4.55, 2.15), (15.0, 3.5, -0.3, 1.4, 4.7, 4.75, 2.2),
    (16.6, 2.8, 0.0, 1.35, 4.2, 4.5, 2.2), (18.0, 1.3, 1.3, 1.3, 0.0, 0.0, 2.2),
])
TOES = [  # centre line from the ball to the tip (outside, height, front) and radii
    ([(-3.05, 1.75, 14.6), (-2.95, 1.55, 17.6), (-2.80, 1.28, 19.7)], (1.45, 1.22, 1.08)),
    ([(-0.95, 1.75, 15.2), (-0.72, 1.85, 17.6), (-0.62, 1.10, 19.75)], (1.05, 0.84, 0.78)),
    ([(0.85, 1.65, 14.9), (1.05, 1.75, 17.0), (1.08, 1.02, 18.9)], (1.00, 0.80, 0.73)),
    ([(2.45, 1.50, 14.2), (2.60, 1.60, 16.0), (2.55, 0.95, 17.75)], (0.97, 0.77, 0.70)),
    ([(3.75, 1.35, 13.0), (3.90, 1.40, 14.6), (3.70, 0.88, 16.2)], (0.97, 0.78, 0.70)),
]
# Arm in its own frame: distance from the shoulder, front, back, centre, outside, inside
ARM = Loft([
    (-4.6, 0.0, 0.0, 0.0, 0.0, 0.0, 2.0), (-3.6, 3.0, -3.2, 0.0, 2.9, 3.0, 2.0),
    (-1.5, 4.7, -4.9, 0.0, 4.5, 4.5, 2.0), (1.5, 5.4, -5.6, 0.0, 5.3, 4.6, 2.0),
    (5.0, 5.3, -5.5, 0.0, 5.3, 4.4, 2.0), (10.0, 4.8, -5.0, 0.0, 4.7, 4.1, 2.0),
    (15.0, 4.6, -4.7, 0.0, 4.2, 3.9, 2.05), (20.0, 4.45, -4.4, 0.0, 3.9, 3.8, 2.05),
    (25.0, 3.95, -4.0, 0.0, 3.8, 3.75, 2.1), (28.0, 3.75, -4.0, 0.0, 3.85, 3.95, 2.15),
    (30.0, 3.8, -4.05, 0.0, 4.0, 4.05, 2.15), (33.0, 4.2, -3.9, 0.0, 4.25, 4.0, 2.1),
    (36.5, 4.35, -3.75, 0.0, 4.2, 3.9, 2.1), (41.0, 3.95, -3.45, 0.0, 3.7, 3.5, 2.1),
    (46.0, 3.35, -3.05, 0.0, 2.95, 2.8, 2.15), (51.0, 2.9, -2.75, 0.0, 2.2, 2.2, 2.25),
    (54.0, 2.8, -2.7, 0.0, 1.95, 1.95, 2.35), (57.0, 2.9, -2.9, 0.0, 1.7, 1.9, 2.4),
    (60.0, 0.0, 0.0, 0.0, 0.0, 0.0, 2.4),
])
PALM = Loft([
    (52.0, 0.0, 0.0, 0.0, 0.0, 0.0, 2.3), (54.5, 2.5, -2.4, 0.0, 1.6, 1.7, 2.3),
    (57.0, 3.1, -3.1, 0.0, 1.55, 1.85, 2.4), (60.0, 3.75, -3.80, 0.0, 1.3, 1.75, 2.4),
    (62.8, 3.95, -3.85, 0.0, 0.95, 1.45, 2.3), (64.6, 3.4, -3.1, -0.1, 0.50, 1.15, 2.2),
    (65.9, -0.2, -0.2, -0.2, 0.0, 0.0, 2.2),
])
# knuckle (down, front), spread, bend of the three joints, lengths, radii
FINGERS = [
    ((64.3, 2.95), 3.0, (16, 26, 14), (4.5, 2.6, 2.1), (0.95, 0.86, 0.78, 0.62)),
    ((64.8, 0.95), 0.5, (20, 32, 16), (5.0, 3.0, 2.2), (0.96, 0.88, 0.80, 0.63)),
    ((64.4, -1.05), -2.0, (25, 36, 18), (4.6, 2.8, 2.2), (0.91, 0.83, 0.75, 0.60)),
    ((63.4, -2.90), -5.0, (28, 36, 20), (3.6, 2.1, 1.9), (0.81, 0.73, 0.66, 0.53)),
]
THUMB = ([(-0.6, 57.2, 2.2), (-1.5, 60.8, 4.7), (-2.0, 64.0, 5.75), (-2.25, 66.6, 5.75)],
         (1.35, 1.08, 0.98, 0.72))
# Head frame: x = left, y above the chin, z in front of the ear
HEAD_ORIGIN = np.array([0.0, 152.2, 1.2])
HEAD_SCALE = 1.036
HEAD = Loft([
    (22.1, -0.8, -0.8, -0.8, 0.0, 0.0, 2.0), (21.5, 2.9, -4.1, -0.8, 3.3, 3.3, 2.0),
    (20.5, 5.55, -6.2, -0.7, 5.0, 5.0, 2.0), (19.0, 7.85, -7.9, -0.5, 6.3, 6.3, 2.05),
    (17.5, 9.1, -8.85, -0.2, 7.1, 7.1, 2.1), (15.5, 9.75, -9.4, 0.0, 7.55, 7.55, 2.15),
    (13.7, 9.72, -9.4, 0.1, 7.5, 7.5, 2.2), (12.3, 9.25, -9.0, 0.2, 7.3, 7.3, 2.2),
    (11.2, 8.95, -8.6, 0.4, 7.1, 7.1, 2.15), (9.8, 8.85, -8.1, 0.6, 6.9, 6.9, 2.1),
    (8.6, 9.0, -7.2, 0.8, 6.75, 6.75, 2.05), (7.4, 9.05, -5.6, 1.0, 6.5, 6.5, 2.0),
    (6.2, 8.95, -3.8, 1.1, 6.25, 6.25, 1.95), (5.0, 8.65, -2.4, 1.2, 5.95, 5.95, 1.95),
    (3.9, 8.35, -1.6, 1.3, 5.6, 5.6, 1.95), (3.1, 8.05, -1.2, 1.4, 5.3, 5.3, 1.95),
    (1.8, 8.45, -1.0, 1.6, 4.8, 4.8, 1.95), (0.8, 8.15, -0.8, 1.8, 4.3, 4.3, 1.95),
    (-0.2, 6.9, -0.4, 2.0, 3.6, 3.6, 2.0), (-0.9, 2.0, 2.0, 2.0, 0.0, 0.0, 2.0),
])
NECK = Loft([
    (11.0, 0.5, -6.9, -3.0, 5.0, 5.0, 2.1), (8.0, 1.5, -7.2, -3.0, 5.4, 5.4, 2.1),
    (5.0, 2.8, -7.0, -2.6, 5.4, 5.4, 2.1), (2.5, 3.3, -7.1, -2.4, 5.3, 5.3, 2.1),
    (0.0, 3.3, -7.6, -2.4, 5.3, 5.3, 2.1), (-2.0, 3.3, -8.4, -2.6, 5.5, 5.5, 2.1),
    (-4.0, 3.1, -9.4, -3.0, 6.0, 6.0, 2.05), (-6.0, 2.6, -10.1, -3.6, 6.8, 6.8, 2.0),
    (-8.0, 2.5, -11.2, -4.2, 8.0, 8.0, 2.0), (-10.0, 2.6, -11.9, -4.4, 9.0, 9.0, 2.0),
])
EAR_AT = np.array([6.95, 11.0, -0.75])
EYE = np.array([3.15, 11.25, 6.72])                          # closed lids over the eyeball
EYE_SIZE = np.array([1.90, 1.50, 1.55])

ARM_OUT = np.array([math.cos(ARM_TILT), math.sin(ARM_TILT), 0.0])
FAR = 9.0                                                    # "nothing near" in centimetres


def on_trunk(angle: float, y: float) -> tuple[float, float, float]:
    """Point on the surface of the trunk; 0 degrees is the front, 90 degrees the side."""
    a = math.radians(angle)
    inside, outside = 0.0, 30.0
    for _ in range(24):
        r = 0.5 * (inside + outside)
        level = TRUNK(np.array([r * math.sin(a)]), np.array([y]), np.array([r * math.cos(a)]))
        inside, outside = (r, outside) if float(level[0]) < 0.0 else (inside, r)
    return inside * math.sin(a), y, inside * math.cos(a)


def on_leg(x: float, y: float, z: float) -> tuple[float, float, float]:
    """Point beside the leg axis -> figure."""
    return LEG_X * 100 + x, y, z


def on_arm(x: float, s: float, z: float) -> tuple[float, float, float]:
    """Point in the frame of the arm -> figure."""
    q = SHOULDER * 100 + x * ARM_OUT + s * ARM_DIR + np.array([0, 0, z])
    return float(q[0]), float(q[1]), float(q[2])


def on_head(x: float, y: float, z: float) -> tuple[float, float, float]:
    """Point in the frame of the head -> figure."""
    q = HEAD_ORIGIN + HEAD_SCALE * np.array([x, y, z])
    return float(q[0]), float(q[1]), float(q[2])


def on_lid(x: float, y: float) -> tuple[float, float, float]:
    """Point on the front of the closed lids (frame of the head) -> figure."""
    q = 1.0 - ((x - EYE[0]) / EYE_SIZE[0]) ** 2 - ((y - EYE[1]) / EYE_SIZE[1]) ** 2
    return on_head(x, y, float(EYE[2] + EYE_SIZE[2] * math.sqrt(max(q, 0.05))))


def arm_frame(p: Points) -> Points:
    """Figure -> frame of the arm."""
    s = SHOULDER * 100
    c, t = math.cos(ARM_TILT), math.sin(ARM_TILT)
    dx, dy = p[0] - s[0], p[1] - s[1]
    return dx * c + dy * t, dx * t - dy * c, p[2] - s[2]


def finger_points(k: int) -> Array:
    """Joint centres of a finger."""
    (down, front), spread, bends, lengths, _ = FINGERS[k]
    p = np.array([0.05, down - 0.8, front])
    out = [p]
    a = 0.0
    for b, le in zip(bends, lengths):
        a += math.radians(b)
        s = math.radians(spread)
        p = p + le * np.array([-math.sin(a), math.cos(a) * math.cos(s),
                               math.cos(a) * math.sin(s)])
        out.append(p)
    return np.array(out)


# ---------------------------------------------------------------------------
# Sculpting: strokes of a clay brush (height > 0) or a crease brush (height < 0)
# curve, radius, height, sharpness (2 = soft bell, 4 = flat plate with an edge)
# ---------------------------------------------------------------------------
RELIEF = 1.45                                    # how strongly the muscles stand out


def body_strokes() -> list[Stroke]:
    """Secondary and fine forms of the left half of the body."""
    out: list[Stroke] = []

    def add(place: Callable[..., tuple[float, float, float]] | None, pts: Sequence[Sequence[float]],
            r: float, h: float, sharp: float = 2.0) -> None:
        q = [place(*a) for a in pts] if place else [tuple(a) for a in pts]
        curve = smooth_curve(q, 6 * len(q)) if len(q) > 2 else np.array(q, float)
        relief = 1.0 if place in (on_head, on_lid) else 1.25 if len(q) == 1 or sharp > 2 else RELIEF
        out.append((curve, r, h * relief, sharp))

    trunk, leg, arm, head = None, on_leg, on_arm, on_head
    # --- chest, shoulder girdle
    add(trunk, [(3.5, 132.5, 11.2), (8.5, 133.0, 10.2), (12.5, 135.5, 6.6)], 3.8, 0.55)
    add(trunk, [(2.0, 127.0, 11.6), (7.0, 126.8, 10.9), (11.5, 129.0, 8.6), (14.6, 133.5, 4.6)],
        1.6, -0.30)
    add(trunk, [(0.0, 141.0, 8.0), (0.0, 134.0, 11.3), (0.0, 124.0, 11.0)], 1.8, -0.32)
    add(trunk, [(1.8, 143.6, 4.2), (6.5, 144.2, 3.8), (11.5, 145.6, 1.4), (16.2, 146.2, -1.6)],
        1.15, 0.30)
    add(trunk, [(4.5, 146.0, 1.4), (10.0, 147.0, -1.0)], 1.8, -0.22)
    add(trunk, [(6.0, 141.3, 6.2), (12.0, 142.2, 3.6)], 1.8, -0.15)
    add(trunk, [(0.0, 143.8, 4.2)], 1.3, -0.55)
    add(trunk, [(16.4, 146.0, -3.0)], 1.5, 0.22)
    # --- shoulder blade and back
    add(trunk, [(8.5, 137.0, -12.2), (9.0, 130.0, -12.4)], 4.6, 0.65)
    add(trunk, [(15.5, 145.0, -5.0), (11.5, 142.8, -9.2), (7.5, 140.6, -11.6)], 1.1, 0.38)
    add(trunk, [(6.2, 139.5, -12.4), (6.4, 132.0, -12.6), (8.6, 125.0, -12.0)], 1.0, -0.26)
    add(trunk, [(8.8, 125.3, -11.8)], 2.0, 0.28)
    add(trunk, [(0.0, 144.0, -11.6), (0.0, 130.0, -12.6), (0.0, 115.0, -9.4), (0.0, 101.0, -10.4)],
        1.7, -0.52)
    add(trunk, [(0.0, 146.8, -10.2)], 2.2, 0.14)
    add(trunk, [(3.0, 121.0, -10.2), (3.0, 111.0, -8.8), (3.0, 102.0, -10.0)], 2.1, 0.42)
    add(trunk, [(14.4, 131.0, -6.5), (13.6, 122.0, -7.2), (10.5, 112.0, -7.6)], 3.0, 0.45)
    add(trunk, [(5.2, 98.6, -10.8)], 1.3, -0.30)
    # --- ribs, belly, flank
    add(trunk, [(1.5, 121.5, 10.6), (5.0, 116.5, 9.8), (9.5, 111.5, 7.6), (13.0, 109.0, 2.5)],
        2.0, -0.18)
    add(trunk, [(4.5, 119.5, 10.2), (10.0, 114.5, 8.0)], 2.0, 0.16)
    add(trunk, [(0.0, 122.0, 10.8), (0.0, 100.0, 9.8)], 1.3, -0.16)
    add(trunk, [(3.4, 119.0, 10.0), (3.6, 100.0, 9.6)], 2.4, 0.20)
    add(trunk, [(7.4, 117.0, 8.9), (7.6, 106.0, 8.8), (5.8, 96.0, 8.9)], 1.7, -0.16)
    for y in (127.0, 123.6, 120.2, 116.8, 113.6):
        add(on_trunk, [(38, y - 4.8), (62, y - 2.8), (88, y + 0.6), (118, y + 4.0)], 1.35, 0.070)
    add(trunk, [(13.6, 107.5, 3.0), (14.4, 103.0, 0.0), (12.6, 104.0, -5.0)], 2.2, 0.35)
    add(trunk, [(11.6, 99.5, 6.6), (14.6, 101.0, 1.4), (13.6, 101.2, -4.0), (9.0, 100.4, -8.6)],
        1.4, -0.18)
    add(trunk, [(11.4, 98.2, 6.6)], 1.4, 0.24)
    add(trunk, [(12.6, 95.5, 6.6), (8.5, 89.5, 8.8), (4.2, 84.5, 8.2)], 1.9, -0.22)
    # --- buttocks and hip
    add(trunk, [(8.4, 92.0, -11.6), (9.0, 86.5, -11.4)], 4.6, 0.95)
    add(trunk, [(0.0, 93.0, -12.8), (0.0, 84.0, -11.0)], 1.7, -0.95)
    add(trunk, [(13.0, 98.5, -5.0), (15.4, 95.0, -2.6)], 3.8, 0.20)
    add(trunk, [(15.6, 90.0, -6.4)], 3.4, -0.34)
    add(trunk, [(17.2, 90.5, -0.6)], 3.4, 0.14)
    add(trunk, [(3.0, 80.6, -8.6), (8.5, 79.6, -9.6), (13.5, 81.2, -7.8)], 1.5, -0.46)
    # --- thigh
    add(leg, [(2.0, 90, 7.8), (1.2, 78, 8.8), (0.7, 66, 8.2), (0.3, 58, 7.0)], 2.7, 0.34)
    add(leg, [(6.0, 80, 4.6), (6.2, 70, 4.4), (5.4, 62, 4.6), (4.2, 56.6, 4.7)], 2.9, 0.42)
    add(leg, [(-5.0, 64, 4.0), (-4.6, 58.5, 4.7), (-3.8, 55.4, 5.0)], 2.2, 0.62)
    add(leg, [(3.6, 82, 7.4), (3.4, 70, 7.4), (2.6, 60, 6.6)], 1.6, -0.14)
    add(leg, [(-3.2, 74, 7.2), (-2.8, 62, 6.6)], 1.5, -0.14)
    add(leg, [(7.6, 84, 1.8), (7.4, 72, -0.4), (6.0, 60, -1.2), (5.4, 53, -1.4)], 2.0, -0.24)
    add(leg, [(3.4, 78, -7.8), (4.2, 66, -6.0), (4.6, 58, -4.6)], 2.2, 0.42)
    add(leg, [(-2.6, 78, -7.8), (-3.4, 66, -6.4), (-3.8, 58, -5.0)], 2.2, 0.36)
    add(leg, [(0.2, 74, -8.4), (0.2, 58, -6.4)], 1.4, -0.26)
    add(leg, [(-6.6, 80, 3.4), (-6.0, 70, 1.4), (-5.4, 58, -1.4)], 1.4, 0.20)
    # --- knee cap, its ligament and the hollows beside it
    add(leg, [(0.2, 57.0, 6.8)], 2.6, -0.22)
    add(leg, [(0.05, 52.9, 6.2), (0.05, 51.2, 6.2)], 2.45, 0.48, 2.6)
    add(leg, [(3.15, 53.0, 5.0), (3.4, 49.8, 4.7)], 1.6, -0.20)
    add(leg, [(-3.15, 53.0, 5.1), (-3.4, 49.8, 4.8)], 1.6, -0.20)
    add(leg, [(0.05, 49.4, 6.0), (0.05, 44.6, 5.2)], 1.10, 0.26)
    add(leg, [(1.9, 48.2, 5.4)], 1.0, -0.16)
    add(leg, [(-1.9, 48.2, 5.4)], 1.0, -0.16)
    add(leg, [(0.0, 44.9, 5.2)], 1.7, 0.26)
    add(leg, [(4.9, 45.9, -1.4)], 1.70, 0.24)
    add(leg, [(5.3, 51.2, 0.4)], 2.0, 0.18)
    add(leg, [(-5.4, 51.2, 0.4)], 2.2, 0.24)
    # --- back of the knee
    add(leg, [(4.4, 59, -4.6), (4.6, 53, -4.0), (4.8, 47.4, -2.4)], 1.20, 0.32)
    add(leg, [(-4.0, 59, -4.9), (-4.3, 53, -4.2), (-4.3, 47, -2.8)], 1.25, 0.30)
    add(leg, [(0.1, 54.0, -5.8), (0.1, 48.8, -5.4)], 2.0, -0.36)
    # --- lower leg
    add(leg, [(2.6, 47.5, -5.2), (2.9, 42.0, -6.4), (2.9, 35.0, -6.4)], 2.7, 0.36)
    add(leg, [(-2.6, 47.0, -5.2), (-2.9, 41.0, -6.5), (-3.0, 33.0, -6.4)], 2.8, 0.44)
    add(leg, [(0.0, 46.0, -6.0), (0.0, 37.0, -8.0)], 0.9, -0.26)
    add(leg, [(4.4, 33.6, -4.2), (2.4, 31.2, -6.2), (0.2, 30.4, -7.0)], 2.3, -0.10)
    add(leg, [(-0.2, 29.0, -6.8), (-3.6, 30.0, -5.2)], 2.3, -0.10)
    add(leg, [(4.0, 37.0, -3.6), (3.2, 23.0, -3.4)], 1.9, 0.14)
    add(leg, [(4.9, 42, -2.6), (4.6, 34, -1.9), (3.6, 24, -1.5), (3.0, 16, -1.3)], 1.9, -0.09)
    add(leg, [(4.7, 40, 0.2), (4.2, 30, 0.0), (3.2, 20, -0.4)], 1.7, 0.12)
    add(leg, [(4.2, 41, 1.9), (3.6, 30, 1.5), (2.8, 20, 1.0)], 1.2, -0.08)
    add(leg, [(2.4, 41.5, 3.9), (2.1, 32, 3.5), (1.3, 22, 3.2)], 1.5, 0.26)
    add(leg, [(-0.7, 43.5, 4.8), (-0.6, 32, 4.0), (-0.3, 19, 3.4)], 0.75, 0.20)
    add(leg, [(0.0, 25.0, -5.6), (0.0, 18.0, -4.6), (0.0, 11.0, -4.2), (0.0, 5.0, -5.4)],
        1.10, 0.36)
    add(leg, [(2.4, 23, -3.4), (2.2, 15, -2.8), (2.4, 9.0, -3.0), (2.5, 6.0, -3.4)], 1.6, -0.44)
    add(leg, [(-2.3, 23, -3.3), (-2.2, 15, -2.7), (-2.4, 9.5, -2.8), (-2.5, 6.5, -3.4)], 1.6, -0.42)
    # --- ankle and foot
    add(leg, [(3.1, 15.0, -0.9), (3.15, 10.5, -0.9), (3.2, 7.4, -1.0)], 1.0, 0.18)
    add(leg, [(3.25, 7.5, -1.0)], 1.45, 0.50, 2.4)
    add(leg, [(-3.15, 8.7, 0.5)], 1.60, 0.48, 2.4)
    add(leg, [(3.1, 5.4, 0.8)], 1.9, -0.13)
    add(leg, [(0.6, 9.4, 4.2), (-0.8, 7.2, 7.0), (-2.4, 4.2, 12.4)], 0.55, 0.22)
    add(leg, [(1.6, 7.8, 5.2), (1.9, 4.3, 12.0)], 0.45, 0.13)
    add(leg, [(0.2, 7.0, 7.6), (0.3, 4.3, 12.6)], 0.40, 0.12)
    add(leg, [(3.0, 5.6, 8.0), (3.6, 3.2, 11.8)], 0.45, 0.10)
    add(leg, [(2.7, 5.2, 4.4)], 1.2, 0.28)
    add(leg, [(4.3, 1.9, 6.2)], 1.6, 0.14)
    add(leg, [(-4.6, 2.0, 14.8)], 1.1, 0.32)
    add(leg, [(4.6, 1.5, 13.2)], 1.4, 0.14)
    add(leg, [(0.0, 7.6, -5.2)], 1.9, -0.13)
    # --- upper arm
    add(arm, [(4.6, 3.5, 0.4), (4.8, 7.5, 0.2)], 2.6, 0.36)
    add(arm, [(1.8, 1.5, 5.2), (3.8, 6.5, 3.9), (4.5, 12.0, 0.9)], 1.25, -0.28)
    add(arm, [(1.8, 1.5, -5.4), (3.8, 7.0, -3.9), (4.5, 12.0, -0.7)], 1.25, -0.26)
    add(arm, [(3.0, 4.5, 3.6), (4.4, 10.5, 1.2)], 0.9, 0.10)
    add(arm, [(2.4, 5, -4.9), (3.2, 12, -4.3), (2.9, 19, -3.9), (2.2, 25, -3.7)], 2.1, 0.34)
    add(arm, [(-0.8, 6, -5.2), (-1.0, 14, -4.7), (-1.0, 23, -4.1)], 2.1, 0.26)
    add(arm, [(1.2, 20.5, -4.3), (0.9, 25.5, -4.0)], 1.3, -0.26)
    add(arm, [(0.4, 9, 4.6), (0.3, 16, 4.7), (0.0, 22, 4.2)], 2.0, 0.50)
    add(arm, [(4.3, 13.5, 0.4), (3.9, 20.0, 0.9), (3.6, 25.5, 1.0)], 1.4, -0.22)
    # --- elbow and forearm
    add(arm, [(0.6, 28.6, -4.0), (0.6, 30.0, -4.1)], 1.25, 0.45)
    add(arm, [(2.6, 28.8, -3.3)], 1.2, -0.22)
    add(arm, [(-1.8, 28.8, -3.5)], 1.2, -0.20)
    add(arm, [(3.7, 28.6, -1.0)], 1.0, 0.24)
    add(arm, [(-3.9, 28.8, -1.0)], 1.0, 0.34)
    add(arm, [(-1.2, 28.6, 3.9), (1.2, 29.6, 3.9)], 1.0, -0.24)
    add(arm, [(3.2, 25.5, 1.8), (3.2, 32.0, 3.0), (2.2, 40.0, 3.4), (1.4, 47.0, 3.0)], 1.5, 0.44)
    add(arm, [(3.3, 31.5, -1.4), (2.8, 38.0, -1.4), (2.0, 46.0, -1.0)], 1.4, 0.26)
    add(arm, [(4.1, 31.5, 1.0), (3.4, 40.0, 1.2), (2.5, 47.0, 1.0)], 1.1, -0.14)
    add(arm, [(1.4, 32.0, -3.8), (1.2, 42.0, -3.3), (0.9, 51.0, -2.6)], 0.9, -0.11)
    add(arm, [(-2.8, 32.0, -1.0), (-2.2, 41.0, -0.8)], 2.0, 0.30)
    # --- wrist and hand
    add(arm, [(1.55, 52.6, -2.0)], 1.25, 0.26)
    add(arm, [(0.4, 54.0, 2.7)], 0.80, 0.16)
    add(arm, [(1.8, 55.2, 0.2)], 1.1, -0.12)
    add(arm, [(-1.7, 62.0, 0.0)], 1.6, -0.34)
    for k in range(4):
        c = finger_points(k)
        add(arm, [tuple(c[0] + (0.90, 0.75, 0))], 0.95, 0.15)
        add(arm, [(1.3, 57.6, c[0][2] * 0.45), tuple(c[0] + (1.0, -0.4, 0))], 0.34, 0.10)
    for a, b in ((0, 1), (1, 2), (2, 3)):
        m = (finger_points(a)[0] + finger_points(b)[0]) / 2
        add(arm, [tuple(m + (1.1, -3.4, 0)), tuple(m + (0.8, 1.4, 0))], 0.55, -0.12)
    # --- neck
    add(head, [(5.9, 8.0, -2.2), (5.3, 3.0, -0.2), (3.7, -2.5, 1.9), (1.5, -7.6, 2.9)], 1.15, 0.46)
    add(head, [(5.4, 2.0, -3.0), (5.4, -2.0, -1.6), (4.6, -5.6, 0.0)], 1.1, -0.26)
    add(head, [(3.0, 0.8, 2.6), (2.2, -3.0, 3.0), (1.0, -6.6, 2.9)], 0.9, -0.24)
    add(head, [(0.0, -1.4, 3.5), (0.0, -2.4, 3.5)], 1.15, 0.32)
    add(head, [(2.0, 6.0, -7.4), (2.4, -2.0, -8.2)], 1.6, 0.24)
    add(head, [(0.0, 7.0, -7.4), (0.0, -1.0, -8.0)], 0.9, -0.24)
    # --- skull and face
    add(head, [(6.9, 10.2, 1.4), (6.0, 9.9, 4.6), (4.6, 9.7, 6.9)], 1.5, 0.30)
    add(head, [(5.7, 7.2, 4.6), (4.6, 6.6, 6.2)], 2.0, -0.18)
    add(head, [(6.0, 7.4, 1.9), (5.8, 4.4, 1.9)], 1.80, 0.24)
    add(head, [(5.6, 3.6, 0.9)], 1.5, 0.10)
    add(head, [(7.0, 15.4, 4.9), (7.2, 13.2, 4.9)], 2.6, -0.28)
    add(head, [(1.2, 13.15, 9.75), (2.8, 13.45, 9.4), (4.6, 13.1, 8.2)], 0.85, 0.24)
    add(head, [(6.4, 8.6, -2.6)], 1.2, 0.26)
    add(head, [(0.0, 12.6, -9.3)], 1.8, 0.16)
    add(head, [(2.0, 8.3, 9.2), (2.9, 6.6, 8.5), (3.2, 5.2, 7.7)], 0.50, -0.20)
    add(head, [(0.0, 7.0, 9.25), (0.0, 6.4, 9.2)], 0.36, -0.10)
    add(head, [(0.0, 1.7, 8.5)], 1.35, 0.20)
    add(head, [(2.3, 10.4, 8.7), (3.4, 10.0, 8.5), (4.6, 10.2, 7.6)], 0.42, -0.10)
    add(on_lid, [(1.95, 11.12), (2.5, 10.90), (3.2, 10.80), (3.9, 10.88), (4.45, 11.12)],
        0.26, -0.32)
    add(on_lid, [(1.95, 11.65), (2.6, 11.98), (3.3, 12.08), (4.0, 11.95), (4.5, 11.62)],
        0.26, -0.20)
    add(head, [(0.0, 5.15, 9.10), (1.0, 5.19, 8.86), (1.9, 5.13, 8.22), (2.75, 5.0, 7.45)],
        0.24, -0.24)
    return out


STROKES: list[Stroke] = []


def apply_strokes(d: Array, p: Points) -> Array:
    """Adds every stroke to a block of the distance field (only where it reaches)."""
    ax = [np.asarray(q).ravel() for q in p]
    d = np.array(d, copy=True)
    for curve, r, h, sharp in STROKES:
        lo, hi = curve.min(0) - 2.3 * r, curve.max(0) + 2.3 * r
        if any(ax[i][-1] < lo[i] or ax[i][0] > hi[i] for i in range(3)):
            continue
        s = [slice(int(np.searchsorted(ax[i], lo[i])), int(np.searchsorted(ax[i], hi[i], "right")))
             for i in range(3)]
        if any(t.stop <= t.start for t in s):
            continue
        q = [p[0][s[0], :, :], p[1][:, s[1], :], p[2][:, :, s[2]]]
        steps = np.linalg.norm(np.diff(curve, axis=0), axis=1)
        length = float(steps.sum())
        best = sum((q[i] - curve[0][i]) ** 2 for i in range(3))
        at = np.zeros_like(best)
        start = 0.0
        for a, b, step in zip(curve[:-1], curve[1:], steps):
            ab = b - a
            t = np.clip(sum((q[i] - a[i]) * ab[i] for i in range(3)) / max(step * step, 1e-9),
                        0, 1)
            e = sum((q[i] - a[i] - t * ab[i]) ** 2 for i in range(3))
            at = np.where(e < best, start + t * step, at)
            best = np.minimum(best, e)
            start += step
        lift = h * np.exp(-1.4 * (best / (r * r)) ** (sharp / 2))
        if length > 2.2 * r:                               # the brush fades in and out
            fade = min(0.40 * length, 5.0 * r)
            lift = lift * (0.12 + 0.88 * smoothstep(0.0, fade, np.minimum(at, length - at)))
        d[s[0], s[1], s[2]] -= lift
    return d


def outside(p: Points, lo: Sequence[float], hi: Sequence[float]) -> bool:
    """True if a block of points lies completely outside a box."""
    return any(float(np.min(p[i])) > hi[i] or float(np.max(p[i])) < lo[i] for i in range(3))


def ear_field(p: Points) -> Array:
    """Outer ear: plate, rim, inner fold, tragus and lobe."""
    tilt, flare = math.radians(12), math.radians(24)
    q = [p[i] - EAR_AT[i] for i in range(3)]
    v = q[1] * math.cos(tilt) - q[2] * math.sin(tilt)           # up along the ear
    u0 = q[2] * math.cos(tilt) + q[1] * math.sin(tilt)          # to the front
    u = u0 * math.cos(flare) - q[0] * math.sin(flare)
    w = q[0] * math.cos(flare) + u0 * math.sin(flare)           # away from the head
    e = (u, v, w)
    plate = ellipsoid(e, (-0.35, 0.35, 0.25), (1.50, 2.75, 0.30))
    rim = tube(e, [(0.55, -0.05, 0.05), (1.05, 0.75, 0.35), (1.02, 1.75, 0.50), (0.45, 2.65, 0.58),
                   (-0.55, 2.95, 0.62), (-1.45, 2.40, 0.66), (-1.80, 1.35, 0.68),
                   (-1.72, 0.20, 0.64), (-1.40, -0.85, 0.55), (-0.95, -1.70, 0.45)],
               (0.16, 0.24, 0.27, 0.29, 0.30, 0.29, 0.27, 0.24, 0.22, 0.24), 26)
    fold = tube(e, [(-0.35, -1.25, 0.42), (-0.85, -0.55, 0.55), (-0.98, 0.45, 0.62),
                    (-0.70, 1.35, 0.60), (-0.15, 1.95, 0.48)], (0.24, 0.25, 0.27, 0.27, 0.16), 14)
    fork = tube(e, [(-0.75, 1.10, 0.58), (-0.05, 1.30, 0.48), (0.55, 1.35, 0.30)],
                (0.22, 0.18, 0.12), 8)
    lobe = ellipsoid(e, (-0.10, -2.15, 0.28), (0.78, 0.80, 0.27))
    tragus = ellipsoid(e, (0.78, -0.55, 0.30), (0.30, 0.52, 0.34))
    anti = ellipsoid(e, (-0.05, -1.30, 0.42), (0.36, 0.28, 0.28))
    d = smin(plate, rim, 0.22)
    d = smin(d, fold, 0.25)
    d = smin(d, fork, 0.25)
    d = smin(d, lobe, 0.40)
    d = smin(d, anti, 0.22)
    bowl = ellipsoid(e, (0.10, -0.25, 0.55), (0.72, 0.85, 0.62))
    d = smax(d, -bowl, 0.18)
    d = smax(d, -ellipsoid(e, (0.18, 0.72, 0.52), (0.62, 0.36, 0.36)), 0.15)
    return smin(d, tragus, 0.30)


def leg_field(p: Points) -> Array:
    """Leg with foot and toes."""
    x = p[0] - LEG_X * 100
    d = LEG(x, p[1], p[2])
    if outside(p, (0, -5, -12), (30, 16, 26)):
        return d
    foot = FOOT(x, p[2], p[1])
    toes = None
    q = (x, p[1], p[2])
    for pts, r in TOES:
        c = smooth_curve(pts, 7)
        e = tube(q, c, r)
        toes = e if toes is None else smin(toes, e, 0.12)
    foot = smin(foot, toes, 0.7)
    foot = smax(foot, -ellipsoid(q, (-3.7, -0.3, 5.6), (3.0, 2.0, 4.8)), 1.1)      # arch
    foot = smin(foot, d, 3.2)
    return smax(foot, -p[1], 0.35)


def arm_field(p: Points) -> Array:
    """Arm with hand and fingers."""
    q = arm_frame(p)
    d = ARM(*q)
    if float(np.max(q[1])) < 48:
        return d
    palm = PALM(*q)
    palm = smin(palm, ellipsoid(q, (-0.9, 59.6, 2.5), (1.35, 3.4, 1.7)), 0.8)
    palm = smin(palm, ellipsoid(q, (-0.8, 60.0, -2.6), (1.15, 3.6, 1.35)), 0.8)
    fingers = None
    for k in range(4):
        c, r = finger_points(k), FINGERS[k][4]
        e = tube(q, c, r)
        for i, amount in ((1, 0.12), (2, 0.08)):                    # knuckles
            e = e + blob(q, c[i] + (r[i] * 0.7, 0, 0), (0.5, 0.5, 0.6), amount)
            e = e + blob(q, c[i] - (r[i] * 0.9, 0, 0), (0.35, 0.25, 0.7), -0.08)
        fingers = e if fingers is None else smin(fingers, e, 0.12)
    palm = smin(palm, fingers, 0.85)
    palm = smin(palm, tube(q, THUMB[0], THUMB[1], 13, 0.1), 0.75)
    return smin(d, palm, 1.0)


def head_field(p: Points) -> Array:
    """Head and neck in the frame of the head."""
    x, y, z = p
    neck = NECK(x, y, z)
    if float(np.max(y)) < -2.5:
        return neck
    skull = HEAD(x, y, z)
    skull = skull + blob(p, (3.1, 11.75, 9.0), (1.7, 0.95, 1.5), -0.55)     # eye socket
    skull = skull + blob(p, (1.5, 12.0, 9.4), (0.7, 0.9, 0.9), -0.38)
    jaw = 0.905 * (0.15 + 0.50 * np.maximum(6.6 - z, 0.0) + 0.02 * (x * x) - y)
    skull = np.where(y < 9.5, smax(skull, jaw, 1.6), skull)
    if float(np.max(z)) > 3.0:
        nose = tube(p, [(0, 12.4, 8.80), (0, 11.2, 9.25), (0, 10.0, 9.85), (0, 8.95, 10.35)],
                    (0.52, 0.52, 0.60, 0.74), 9, 0.1)
        nose = smin(nose, ellipsoid(p, (0, 8.70, 10.50), (0.84, 0.74, 0.80)), 0.5)
        nose = smin(nose, cone(p, (0.55, 11.4, 8.5), (0.95, 8.9, 9.1), 0.45, 0.80), 0.6)
        nose = smin(nose, ellipsoid(p, (0.98, 8.36, 9.40), (0.74, 0.64, 1.02)), 0.65)
        nose = smin(nose, cone(p, (0, 8.15, 10.30), (0, 7.80, 9.2), 0.42, 0.50), 0.60)
        skull = smin(skull, nose, 0.65)
        skull = smax(skull, -ellipsoid(p, (0.58, 7.62, 9.80), (0.24, 0.30, 0.46)), 0.36)
        up = tube(p, [(0, 5.72, 8.93), (0.75, 5.74, 8.83), (1.7, 5.45, 8.30), (2.55, 5.10, 7.5)],
                  (0.44, 0.44, 0.34, 0.14), 10)
        low = tube(p, [(0, 4.58, 8.65), (0.9, 4.60, 8.48), (1.8, 4.80, 8.0), (2.55, 5.05, 7.45)],
                   (0.50, 0.48, 0.34, 0.14), 10)
        skull = smin(smin(skull, up, 0.65), low, 0.65)
        skull = smin(skull, ellipsoid(p, EYE, EYE_SIZE), 0.70)
    d = smin(skull, neck, 1.5)
    if outside(p, (3.5, 5.5, -5.5), (12.0, 17.0, 4.0)):
        return d
    return smin(d, ear_field(p), 0.28)


def body_field(p: Points) -> Array:
    """Distance to the unsculpted figure (centimetres, symmetric)."""
    p = (np.abs(p[0]), p[1], p[2])
    y = p[1]
    lo, hi = float(np.min(y)), float(np.max(y))
    shape = np.broadcast_shapes(*[np.shape(a) for a in p])
    d = np.full(shape, FAR)
    if hi > 72 and lo < 158:
        d = np.broadcast_to(TRUNK(*p), shape)
        if hi > 136:
            d = smin(d, cone(p, (3.8, 151.0, -4.6), (14.6, 145.4, -3.4), 2.2, 2.5), 4.0)
            d = smin(d, cone(p, (9.0, 143.5, -2.8), (16.2, 143.2, -2.4), 3.0, 2.8), 3.0)
            d = smin(d, cone(p, (2.4, 148.0, -5.2), (12.0, 143.0, -5.8), 1.7, 2.2), 4.0)
    if lo < 102:
        d = smin(d, leg_field(p), 2.6)
    if not outside(p, (11, 60, -15), (40, 156, 15)):
        d = smin(d, arm_field(p), 0.12 + 2.6 * smoothstep(128.5, 136.0, y))
    if hi > 137:
        q = tuple((p[i] - HEAD_ORIGIN[i]) / HEAD_SCALE for i in range(3))
        d = smin(d, head_field(q) * HEAD_SCALE, 2.0)
    return d


def sculpted_field(p: Points) -> Array:
    """Large forms with all strokes."""
    return apply_strokes(body_field(p), p)


# ---------------------------------------------------------------------------
# Meshing
# ---------------------------------------------------------------------------
def mesh_half(h: float) -> tuple[Array, Array]:
    """Surface of the left half (x >= 0), sampled every h centimetres in small blocks."""
    n = 48
    low = np.array([-3.0 * h, -2.0, -16.0])
    count = np.ceil((np.array([36.0, 178.0, 24.0]) - low) / (h * n)).astype(int)
    band = 5 * h
    grid = openvdb.FloatGrid(band)
    done = 0
    for i, j, k in np.ndindex(*count):
        at = np.array([i, j, k]) * n
        corner = low + at * h
        c = [corner[a] + np.linspace(0, n * h, 5) for a in range(3)]
        rough = body_field((c[0][:, None, None], c[1][None, :, None], c[2][None, None, :]))
        if np.abs(rough).min() > 0.30 * n * h + 0.9:
            if rough.flat[0] < 0:
                grid.fill(tuple(at.tolist()), tuple((at + n - 1).tolist()), -band, False)
            continue
        c = [corner[a] + np.arange(n) * h for a in range(3)]
        d = sculpted_field((c[0][:, None, None], c[1][None, :, None], c[2][None, None, :]))
        grid.copyFromArray(np.clip(d, -band, band).astype(np.float32), tuple(at.tolist()))
        done += 1
    pts, tris, quads = grid.convertToPolygons(0.0, 0.0)
    f = np.vstack([tris.reshape(-1, 3), quads[:, [0, 1, 2]], quads[:, [0, 2, 3]]]).astype(np.int64)
    v = pts.astype(float) * h + low
    p = v[f]
    if np.einsum("ij,ij->i", p[:, 0], np.cross(p[:, 1], p[:, 2])).sum() < 0:
        f = f[:, ::-1].copy()
    print(f"  {done} blocks, {len(f)} triangles", flush=True)
    return largest_piece(v, f)


def nail_plates(v: Array, n: Array) -> tuple[Array, Array]:
    """Slightly raised finger nails; returns the points and their darkness in the groove."""
    dark = np.ones(len(v))
    v = v.copy()
    for c, t, o, le, wi in nail_shapes():
        c = np.array(on_arm(*c))
        t, o = (a[0] * ARM_OUT + a[1] * ARM_DIR + np.array([0, 0, a[2]]) for a in (t, o))
        near = np.nonzero(np.linalg.norm(v - c, axis=1) < 1.3)[0]
        q = v[near] - c
        a, b, u = q @ t, q @ np.cross(t, o), q @ o
        s = (np.abs(a / le) ** 2.6 + np.abs(b / wi) ** 2.6) ** (1 / 2.6) - 1.0
        on = u > -0.4
        v[near] += n[near] * (0.030 * smoothstep(0.10, -0.12, s) * on
                              - 0.035 * np.exp(-((s - 0.14) / 0.13) ** 2) * on)[:, None]
        dark[near] = np.minimum(dark[near], 1 - 0.20 * np.exp(-((s - 0.14) / 0.13) ** 2) * on)
    return v, dark


def cavity(v: Array, f: Array, n: Array, h: float) -> Array:
    """1 on flat and convex skin, smaller in creases."""
    e = np.unique(np.sort(np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1), axis=0)
    cnt = np.maximum(np.bincount(e.ravel(), minlength=len(v)), 1)

    def mean(a: Array) -> Array:
        return (np.bincount(e[:, 0], a[e[:, 1]], len(v))
                + np.bincount(e[:, 1], a[e[:, 0]], len(v))) / cnt

    lap = np.stack([mean(v[:, i]) - v[:, i] for i in range(3)], 1)
    k = np.einsum("ij,ij->i", lap, n) / (h * h)                    # about twice the curvature
    for _ in range(10):
        k = 0.5 * k + 0.5 * mean(k)
    return 1.0 - np.clip(k * 0.45, -0.03, 0.34)


def edge_wanted(v: Array) -> Array:
    """Length of the edges of the final mesh by place (centimetres)."""
    x, y, z = v.T
    q = (v - HEAD_ORIGIN) / HEAD_SCALE
    a = arm_frame((x, y, z))
    on_arm_part = a[0] > -9.0
    size = np.full(len(v), 0.90)

    def at_most(length: float, where: Array) -> None:
        np.minimum(size, 0.90 + (length - 0.90) * np.clip(where, 0, 1), out=size)

    at_most(0.72, (y < 80.0) * 1.0)
    at_most(0.68, on_arm_part * smoothstep(0.0, 10.0, a[1]))
    # the middle of back, chest and skull is the outline in the side view
    at_most(0.58, smoothstep(3.5, 1.5, x) * (y > 84.0))
    at_most(0.55, smoothstep(-3.0, 1.0, q[:, 1]))
    at_most(0.50, smoothstep(37.0, 43.0, y) * smoothstep(63.0, 58.0, y))
    at_most(0.52, on_arm_part * smoothstep(22.0, 26.0, a[1]) * smoothstep(38.0, 34.0, a[1]))
    at_most(0.30, on_arm_part * smoothstep(54.0, 60.0, a[1]))
    at_most(0.32, smoothstep(9.0, 14.0, z) * smoothstep(8.0, 5.0, y))
    at_most(0.30, smoothstep(3.0, 6.5, q[:, 2]) * smoothstep(-1.0, 1.0, q[:, 1])
            * smoothstep(15.0, 12.5, q[:, 1]))
    at_most(0.23, smoothstep(1.25, 0.95, np.linalg.norm((q - EAR_AT) / np.array([1.8, 3.2, 2.0]),
                                                        axis=1)))
    return size


def sculpt(h: float) -> dict[str, Array]:
    """Dense left half (centimetres): v, f, n, shade. Its border lies on x = 0."""
    STROKES[:] = body_strokes()
    v, f = mesh_half(h)
    v = edge_smooth(v, f, 4)
    crown = smoothstep(16.0, 19.5, (v[:, 1] - HEAD_ORIGIN[1]) / HEAD_SCALE)
    v = edge_smooth(v, f, int(8.0 / h), 0.5, crown)
    v, shade = nail_plates(v, vertex_normals(v, f))
    n = vertex_normals(v, f)
    n[np.abs(v[:, 0]) < 1.5 * h, 0] *= 0.5
    shade = shade * cavity(v, f, n, h)
    f, (v, n, shade), inside, _ = split_along(-v[:, 0], f, [v, n, shade])
    v, f, used = compact(v, f[inside])
    v[boundary(f), 0] = 0.0
    return {"v": v, "f": f, "n": n[used], "shade": shade[used]}


def build_skin(dense: dict[str, Array], triangles: int) -> dict[str, Array]:
    """Left half with the final number of triangles, in metres."""
    keep = np.clip(0.2 / edge_wanted(dense["v"]), 0.0, 1.0)
    for less in range(0, 500, 50):                     # the reduction may pinch an edge
        v, f = reduce_mesh(dense["v"], dense["f"], triangles - less, keep)
        if clean(f):
            break
    v[boundary(f), 0] = 0.0
    v, f, _ = compact(v, f[(v[f, 0] != 0.0).any(1)])               # nothing flat on the border
    n, shade = transfer(dense["v"], dense["n"], dense["shade"], v)
    n[v[:, 0] == 0.0, 0] = 0.0
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    return {"v": v / 100.0, "f": f, "n": n, "shade": shade}


def nail_shapes() -> list[tuple[Array, Array, Array, float, float]]:
    """Centre, direction to the tip, outward direction, half length and half width."""
    out = []
    for k in range(4):
        c, r = finger_points(k), FINGERS[k][4]
        t = c[3] - c[2]
        t = t / np.linalg.norm(t)
        o = np.array([t[1], -t[0], 0.0])
        o /= np.linalg.norm(o)
        out.append((c[3] + o * r[3] * 0.8 - t * 0.12, t, o, 0.60, 0.46 * r[3] / 0.6))
    c = np.array(THUMB[0])
    t = c[3] - c[2]
    t /= np.linalg.norm(t)
    o = np.array([0.55, 0.0, 0.83])
    o -= t * (o @ t)
    o /= np.linalg.norm(o)
    out.append((c[3] + o * 0.55 - t * 0.1, t, o, 0.72, 0.58))
    return out


def quantise(w: Array) -> tuple[Array, Array]:
    """Four strongest joints with 8-bit weights that sum to 255."""
    idx = np.argsort(-w, axis=1, kind="stable")[:, :4]
    q = np.take_along_axis(w, idx, 1)
    q = q / q.sum(1, keepdims=True) * 255
    b = np.floor(q).astype(int)
    order = np.argsort(-(q - b), axis=1, kind="stable")
    rank = np.argsort(order, axis=1, kind="stable")
    b += rank < (255 - b.sum(1))[:, None]
    idx = np.where(b > 0, idx, 0)
    return idx.astype(np.uint8), b.astype(np.uint8)


def hemisphere(n: int) -> Array:
    """Cosine-weighted directions around +z."""
    i = np.arange(n) + 0.5
    r = np.sqrt(i / n)
    a = i * math.pi * (3 - math.sqrt(5))
    return np.stack([r * np.cos(a), r * np.sin(a), np.sqrt(1 - r * r)], 1)


# ---------------------------------------------------------------------------
# Weights: smooth bands across the joints. A band lies a little above the joint on the
# side that is stretched, so that the bent knee, elbow and seat keep their volume.
# ---------------------------------------------------------------------------
def joint_weights(v: Array) -> Array:
    """Influence of every joint on every vertex of the left half (metres); rows sum to 1."""
    w = np.zeros((len(v), len(JOINTS)))
    x, y, z = v.T
    q = (x * 100, y * 100, z * 100)
    a = arm_frame(q)
    # arm or trunk
    nearer = np.clip(TRUNK(*q), -4, 9) - np.clip(ARM(*a), -4, 9)
    low = smoothstep(-0.35, 0.35, nearer) * (x > 0.10)
    body = np.minimum(TRUNK(*q), leg_field(q))
    low = np.where(a[1] > 20.0, (arm_field(q) < body) & (x > 0.15) & (y > 0.55), low)
    border = spline([1.28, 1.34, 1.40, 1.46], [0.152, 0.148, 0.150, 0.156], y)
    high = smoothstep(border - 0.036, border + 0.036, x) * (
        0.25 + 0.75 * smoothstep(-5.0, 2.5, a[1]))
    arm = low + (high - low) * smoothstep(1.285, 1.345, y)
    s, front = a[1] / 100, z - SHOULDER[2]
    at = 0.298 + spline([-0.045, 0.0, 0.04], [-0.018, -0.006, 0.0], front)
    half = spline([-0.045, 0.0, 0.04], [0.038, 0.030, 0.026], front)
    fore = smoothstep(at - half, at + half, s)
    hand = smoothstep(0.550 - 0.034, 0.550 + 0.034, s)
    w[:, J["upper_arm_l"]] = arm * (1 - fore)
    w[:, J["forearm_l"]] = arm * fore * (1 - hand)
    w[:, J["hand_l"]] = arm * fore * hand
    rest = 1 - arm
    # leg or pelvis
    edge = spline([-0.14, -0.09, 0.0, 0.06, 0.10], [0.822, 0.836, 0.895, 0.932, 0.940], z)
    half = spline([-0.14, 0.0, 0.10], [0.055, 0.062, 0.085], z)
    thigh = smoothstep(edge + half, edge - half, y) * rest
    at = KNEE_Y + spline([-0.06, 0.0, 0.065], [0.000, 0.008, 0.026], z)
    half = spline([-0.06, 0.0, 0.065], [0.028, 0.036, 0.052], z)
    shank = smoothstep(at + half, at - half, y)
    at = ANKLE_Y + spline([-0.05, 0.0, 0.05], [0.010, 0.004, 0.012], z)
    foot = smoothstep(at + 0.036, at - 0.036, y)
    toe = smoothstep(0.128, 0.160, z)
    left = 0.5 + 0.5 * smoothstep(0.0, 0.028, x)
    w[:, J["thigh_l"]] = thigh * (1 - shank) * left
    w[:, J["thigh_r"]] = thigh * (1 - shank) * (1 - left)
    w[:, J["shank_l"]] = thigh * shank * (1 - foot)
    w[:, J["foot_l"]] = thigh * shank * foot * (1 - toe)
    w[:, J["toe_l"]] = thigh * shank * foot * toe
    rest = rest - thigh
    up = [smoothstep(0.99, 1.13, y), smoothstep(1.14, 1.29, y), smoothstep(1.42, 1.53, y),
          smoothstep(-0.040, 0.040, y - 1.560 + 0.55 * z)]
    for name, nxt in zip(("pelvis", "spine", "chest", "neck"), up):
        w[:, J[name]] += rest * (1 - nxt)
        rest = rest * nxt
    w[:, J["head"]] += rest
    return w


def relax(w: Array, v: Array, f: Array, centre: Array, reach: float, steps: int) -> Array:
    """Smooth brush on the weights around a joint: chest and back follow a raised arm."""
    near = np.linalg.norm(v - centre, axis=1)
    m = smoothstep(reach, 0.55 * reach, near)[:, None]
    e = np.unique(np.sort(np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1), axis=0)
    cnt = np.maximum(np.bincount(e.ravel(), minlength=len(v)), 1)[:, None]
    for _ in range(steps):
        mean = np.zeros_like(w)
        for j in np.nonzero(w.any(0))[0]:
            mean[:, j] = (np.bincount(e[:, 0], w[e[:, 1], j], len(v))
                          + np.bincount(e[:, 1], w[e[:, 0], j], len(v)))
        w = w + 0.7 * m * (mean / cnt - w)
    return w


# ---------------------------------------------------------------------------
# Ambient occlusion
# ---------------------------------------------------------------------------
def bake_occlusion(v: Array, n: Array, w: Array, solid_v: Array, solid_f: Array, solid_w: Array,
                   rays: int, reach: float) -> Array:
    """Open share of the hemisphere over the vertices, 0..1.

    A limb that moves away later must not leave its shadow behind: the free part of an arm and
    the trunk below the arm pit do not darken each other, nor do the two legs.
    """
    dirs = hemisphere(rays)
    arm_of = [J["upper_arm_l"], J["forearm_l"], J["hand_l"]]
    face_w = solid_w[solid_f].mean(1)
    centre = solid_v[solid_f].mean(1)
    arms = face_w[:, arm_of].sum(1) + face_w[:, MIRROR_JOINT[arm_of]].sum(1) > 0.5
    right = (centre[:, 0] < 0) & (centre[:, 1] < 0.80)
    top = centre[:, 1] > 1.33
    keep = {"arm": arms | top, "body": (~arms | top) & ~right}
    trees = {k: BVHTree.FromPolygons(solid_v.tolist(), solid_f[m].tolist(), all_triangles=True)
             for k, m in keep.items()}
    is_arm = w[:, arm_of].sum(1) > 0.5
    occ = np.ones(len(v))
    for i, (o, m) in enumerate(zip(v, n)):
        t = np.cross(m, (0, 1, 0) if abs(m[1]) < 0.9 else (1, 0, 0))
        t /= np.linalg.norm(t)
        d = dirs @ np.stack([t, np.cross(m, t), m])
        cast = trees["arm" if is_arm[i] else "body"].ray_cast
        start = Vector(o + m * 0.0012)
        lost = 0.0
        for r in d.tolist():
            hit = cast(start, r, reach)[3]
            if hit is not None:
                lost += 1.0 - hit / reach
        occ[i] = 1.0 - lost / rays
    return occ


# ---------------------------------------------------------------------------
# Assembly, file, checks
# ---------------------------------------------------------------------------
@dataclass
class Model:
    """The arrays of the file."""
    p: Array
    n: Array
    j: Array
    w: Array
    m: Array
    o: Array
    f: Array


def assemble(half: dict[str, Array], rays: int) -> Model:
    """Weights, mirror image and occlusion."""
    v, f, n = half["v"], half["f"], half["n"]
    w = relax(joint_weights(v), v, f, SHOULDER + np.array([-0.02, -0.03, 0.0]), 0.17, 24)
    w = relax(w, v, f, np.array([LEG_X, HIP_Y, 0.0]), 0.21, 10)
    seam = v[:, 0] == 0.0
    w[seam] = 0.5 * (w[seam] + w[seam][:, MIRROR_JOINT])
    other = np.where(seam, np.arange(len(v)), 0)
    other[~seam] = len(v) + np.arange(int((~seam).sum()))
    full_v = np.vstack([v, v[~seam] * (-1, 1, 1)])
    full_n = np.vstack([n, n[~seam] * (-1, 1, 1)])
    full_w = np.vstack([w, w[~seam][:, MIRROR_JOINT]])
    full_f = np.vstack([f, other[f][:, ::-1]])
    occ = np.ones(len(v))
    if rays:
        occ = bake_occlusion(v, n, w, full_v, full_f, full_w, rays, 0.10)
        e = np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
        occ = (np.bincount(e[:, 0], occ[e[:, 1]], len(occ))
               + np.bincount(e[:, 1], occ[e[:, 0]], len(occ)) + 3 * occ) / (
                   np.bincount(e.ravel(), minlength=len(occ)) + 3.0)
    occ = np.clip(occ * half["shade"], 0, 1)
    occ = np.concatenate([occ, occ[~seam]])
    p = full_v.astype(np.float32)
    area = np.linalg.norm(face_normals(p.astype(float), full_f), axis=1)
    full_f = full_f[area > 1e-11]
    idx, q = quantise(full_w)
    return Model(p, full_n.astype(np.float32), idx, q, np.zeros(len(p), np.uint8),
                 np.round(occ * 255).astype(np.uint8), full_f.astype(np.uint32))


def write_kgm(path: str, m: Model) -> None:
    """Writes the file described in README.md."""
    rec = np.zeros(len(m.p), np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("j", "u1", 4),
                                       ("w", "u1", 4), ("m", "u1"), ("o", "u1"), ("z", "u1", 2)]))
    rec["p"], rec["n"], rec["j"], rec["w"], rec["m"], rec["o"] = m.p, m.n, m.j, m.w, m.m, m.o
    with open(path, "wb") as out:
        out.write(struct.pack("<4s5I", b"KGM1", 1, len(MATERIALS), len(JOINTS), len(m.p), m.f.size))
        for name, rgb, rough in MATERIALS:
            out.write(struct.pack("<16s4f", name.encode("ascii"), *rgb, rough))
        for name, parent, pos in JOINTS:
            out.write(struct.pack("<24si3f", name.encode("ascii"), parent, *pos))
        out.write(rec.tobytes())
        out.write(m.f.astype("<u4").tobytes())


def validate(path: str) -> list[str]:
    """Reads the file again and checks it against the format. Returns the problems."""
    bad: list[str] = []
    data = open(path, "rb").read()
    magic, version, nm, nj, nv, ni = struct.unpack_from("<4s5I", data, 0)

    def check(ok: bool, text: str) -> None:
        if not ok:
            bad.append(text)

    check(magic == b"KGM1" and version == 1, "header")
    check(len(data) == 24 + 32 * nm + 40 * nj + 36 * nv + 4 * ni, "file size")
    check(len(data) < 4 * 1024 * 1024, f"file too big: {len(data)}")
    check(nv <= 60000, f"too many vertices: {nv}")
    check(ni % 3 == 0 and ni // 3 <= 120000, f"too many triangles: {ni // 3}")
    check(1 <= nm <= 16, "number of materials")
    parents = [struct.unpack_from("<24si", data, 24 + 32 * nm + 40 * i)[1] for i in range(nj)]
    check(parents[0] == -1 and all(0 <= p < i for i, p in enumerate(parents) if i), "parents")
    raw = np.frombuffer(data, np.uint8, 36 * nv, 24 + 32 * nm + 40 * nj).reshape(nv, 36)
    xyz = np.frombuffer(raw[:, :24].tobytes(), "<f4").reshape(nv, 6)
    f = np.frombuffer(data, "<u4", ni, 24 + 32 * nm + 40 * nj + 36 * nv).reshape(-1, 3)
    f = f.astype(np.int64)
    check(bool(np.isfinite(xyz).all()), "number is not finite")
    check(bool((raw[:, 28:32].astype(int).sum(1) == 255).all()), "weights do not sum to 255")
    check(int(raw[:, 24:28].max()) < nj, "joint index")
    check(int(raw[:, 32].max()) < nm and not raw[:, 34:36].any(), "material or padding")
    check(int(f.max()) < nv and len(np.unique(f)) == nv, "indices")
    v, n = xyz[:, :3].astype(float), xyz[:, 3:].astype(float)
    check(abs(np.linalg.norm(n, axis=1) - 1).max() < 1e-3, "normals are not unit vectors")
    check(abs(v[:, 1].min()) < 5e-4, f"soles at {v[:, 1].min():.4f}")
    check(abs(v[:, 1].max() - 1.75) < 0.004, f"height {v[:, 1].max():.4f}")
    check(abs(v[:, 0].min() + v[:, 0].max()) < 1e-4, "not centred")
    fn = face_normals(v, f)
    check(np.linalg.norm(fn, axis=1).min() > 1e-12, "empty triangle")
    against = int((np.einsum("ij,ij->i", fn, n[f].sum(1)) <= 0).sum())
    check(against < 0.004 * len(f), f"normals against {against} triangles")
    e = np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    key, count = np.unique(e[:, 0] * nv + e[:, 1], return_counts=True)
    check(int(count.max()) == 1, f"{int((count > 1).sum())} edges are used twice")
    single = int((~np.isin(key, e[:, 1] * nv + e[:, 0])).sum())
    check(single == 0, f"{single} open edges")
    p = v[f]
    volume = np.einsum("ij,ij->i", p[:, 0], np.cross(p[:, 1], p[:, 2])).sum() / 6
    check(volume > 0, "inside out")
    check(len(largest_piece(v, f)[1]) == len(f), "more than one piece")
    print(f"  one closed surface: {single} open edges, volume {volume * 1e3:.1f} l, "
          f"{against} triangles against their normals")
    return bad


def save_blend(path: str, m: Model) -> None:
    """Scene with mesh, material, weights and armature, for looking at and editing."""
    # Blender is z up and the figure looks to -y there: (x, y, z) -> (x, -z, y)
    turn = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], float)
    ob = to_object("character", m.p @ turn.T, m.f.astype(np.int64))
    me = ob.data
    for name, rgb, rough in MATERIALS:
        mat = bpy.data.materials.new(name)
        lin = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in rgb]
        mat.diffuse_color = (*lin, 1.0)
        node = mat.node_tree.nodes.get("Principled BSDF") if mat.node_tree else None
        if node:
            node.inputs["Base Color"].default_value = (*lin, 1.0)
            node.inputs["Roughness"].default_value = rough
        me.materials.append(mat)
    col = me.color_attributes.new("occlusion", "BYTE_COLOR", "POINT")
    o = m.o / 255.0
    rgba = np.stack([o, o, o, np.ones_like(o)], 1).astype(np.float32)
    col.data.foreach_set("color", rgba.ravel())
    me.normals_split_custom_set_from_vertices((m.n @ turn.T).tolist())
    arm = bpy.data.objects.new("skeleton", bpy.data.armatures.new("skeleton"))
    bpy.context.scene.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode="EDIT")
    for name, parent, pos in JOINTS:
        bone = arm.data.edit_bones.new(name)
        bone.head = turn @ np.array(pos)
        bone.tail = bone.head + Vector((0, 0, 0.06))
        if parent >= 0:
            bone.parent = arm.data.edit_bones[JOINTS[parent][0]]
    bpy.ops.object.mode_set(mode="OBJECT")
    for i, (name, _, _) in enumerate(JOINTS):
        vg = ob.vertex_groups.new(name=name)
        w = np.where(m.j == i, m.w, 0).sum(1)
        for q in np.unique(w[w > 0]):
            vg.add(np.nonzero(w == q)[0].tolist(), int(q) / 255.0, "REPLACE")
    ob.parent = arm
    ob.modifiers.new("skeleton", "ARMATURE").object = arm
    bpy.ops.wm.save_as_mainfile(filepath=path, compress=True)
    if os.path.exists(path + "1"):
        os.remove(path + "1")


def main() -> int:
    """Options: --step cm, --triangles n, --rays n, --out file, --no-blend, --dense file
    (keeps the dense sculpture there), --reuse (takes it from there)."""
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []

    def option(name: str, default: str) -> str:
        return args[args.index(name) + 1] if name in args else default

    bpy.ops.wm.read_factory_settings(use_empty=True)
    t = time.time()
    kept = option("--dense", "")
    if "--reuse" in args:
        dense = dict(np.load(kept))
    else:
        dense = sculpt(float(option("--step", "0.15")))
        if kept:
            np.savez(kept, **dense)
    print(f"sculpted: {time.time() - t:.0f} s", flush=True)
    half = build_skin(dense, int(option("--triangles", "58000")))
    print(f"skin: {time.time() - t:.0f} s", flush=True)
    model = assemble(half, int(option("--rays", "128")))
    print(f"assembled: {time.time() - t:.0f} s, {len(model.p)} vertices, {len(model.f)} triangles")
    out = option("--out", os.path.join(HERE, "character.kgm"))
    part = out + ".part"
    write_kgm(part, model)
    problems = validate(part)
    if problems:                                       # the old figure stays in place
        for text in problems:
            print("PROBLEM:", text)
        print("NOT valid, see", part)
        return 1
    os.replace(part, out)
    if "--no-blend" not in args:
        save_blend(os.path.splitext(out)[0] + ".blend", model)
    print("valid", os.path.getsize(out), "bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
