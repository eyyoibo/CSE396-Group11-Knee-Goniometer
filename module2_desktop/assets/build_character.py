"""
@file build_character.py
@brief Builds the figure of the 3D view: character.blend and character.kgm.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali

The body starts from the base mesh of MPFB (CC0 1.0). This script mixes its shape, stands it
upright, works out the muscles, reduces the mesh and computes weights, shade and muscle swell.
See README.md in this folder.
"""

from __future__ import annotations

import gzip
import hashlib
import json
import math
import os
import struct
import sys
import time
import urllib.request
from dataclasses import dataclass
from typing import Sequence

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

HERE = os.path.dirname(os.path.abspath(__file__))
Array = np.ndarray

STATURE = 1.75
MUSCLE = 0.70
LID = (25.0, -6.0)                                         # degrees: upper, lower
# body shape: file, share
SHAPE: list[tuple[str, float]] = [
    ("caucasian-male-young", 1.0),
    ("universal-male-young-maxmuscle-averageweight", MUSCLE),
    ("male-young-maxmuscle-averageweight-idealproportions", MUSCLE),
    ("male-young-averagemuscle-averageweight-idealproportions", 1.0 - MUSCLE),
    ("torso-muscle-pectoral-incr", 0.62), ("torso-muscle-dorsi-incr", 0.58),
    ("torso-vshape-incr", -0.32),
    ("buttocks-volume-incr", 0.55),
    ("l-upperleg-muscle-incr", 0.50), ("r-upperleg-muscle-incr", 0.50),
    ("l-lowerleg-muscle-incr", 0.10), ("r-lowerleg-muscle-incr", 0.10),
    ("l-upperarm-muscle-incr", 0.20), ("r-upperarm-muscle-incr", 0.20),
    ("l-lowerarm-muscle-incr", 0.80), ("r-lowerarm-muscle-incr", 0.80),
]

JOINT_TREE = [("pelvis", -1), ("spine", 0), ("chest", 1), ("neck", 2), ("head", 3),
              ("thigh_l", 0), ("shank_l", 5), ("foot_l", 6), ("toe_l", 7),
              ("thigh_r", 0), ("shank_r", 9), ("foot_r", 10), ("toe_r", 11),
              ("upper_arm_l", 2), ("forearm_l", 13), ("hand_l", 14),
              ("upper_arm_r", 2), ("forearm_r", 16), ("hand_r", 17)]
JOINTS: list[tuple[str, int, tuple[float, float, float]]] = []
J = {name: i for i, (name, _) in enumerate(JOINT_TREE)}
MIRROR_JOINT = np.array(
    [J[n[:-2] + "_r"] if n.endswith("_l") else J[n[:-2] + "_l"] if n.endswith("_r") else i
     for i, (n, _) in enumerate(JOINT_TREE)])
# MPFB, release 2.0.18: the data files of its base mesh are CC0 1.0. None of its code is used.
SOURCE = ("https://raw.githubusercontent.com/makehumancommunity/mpfb2/"
          "d0a32e57a7f915cb2f2b95410e2117648c7bbb7e/src/mpfb/data/")
FILES = {                                                  # path -> SHA-256
    "3dobjs/base.obj":
        "8e761e6624b8f54536409135d1636da63b32486a90d4897f84e121d144f6fb4c",
    "rigs/standard/rig.default.json":
        "8b949de35c2dd70dbb5094e57a8586c3b9a9f650775a293212581a8f67be6797",
    "rigs/standard/weights.default.json":
        "154b866774a8c2b055a8e86419f22a87b76c60440fdcb70bcb78345f00924e89",
    "targets/macrodetails/caucasian-male-young.target.gz":
        "ffe69537e53148edff2776204ba48cf3bf1f3cbc72966592c8a562ab80b07333",
    "targets/macrodetails/universal-male-young-maxmuscle-averageweight.target.gz":
        "833caafc302bd9306de494f32ee1bc51d3a2e6641183329b031ac06ef0f4277e",
    "targets/macrodetails/proportions/male-young-"
    "maxmuscle-averageweight-idealproportions.target.gz":
        "6a6dee42f9acddd3cf4c29eb498757e4cde1b694ade455298d38ee56dbe7f25a",
    "targets/macrodetails/proportions/male-young-"
    "averagemuscle-averageweight-idealproportions.target.gz":
        "b6cccc61b5f5af2e7c668b0a18013e5f3fa8ff082bf8513dcb9578c41275baeb",
    "targets/torso/torso-muscle-pectoral-incr.target.gz":
        "83831fd65509c729bc0b5b3311b5f63bf35a37728e7c22d4425a3c620f2e4069",
    "targets/torso/torso-muscle-dorsi-incr.target.gz":
        "db0e47dd5138a0b397cc4304c529e1ad6ed704f13f9ee5c24aa91c0798c4382f",
    "targets/torso/torso-vshape-incr.target.gz":
        "e1fb879d1a59229f0127af161f7dcdb6a476b734ed3bcf84bea2b379590ce371",
    "targets/buttocks/buttocks-volume-incr.target.gz":
        "44d10afed96b0c29df25d7abe8c2e2f9eb50ad6c1906e2de7ab91612b39177e9",
    "targets/legs/l-upperleg-muscle-incr.target.gz":
        "c8af86a15d35ac926f2526c3fc532d70e43a3390de7f65468642ac5558bbf27b",
    "targets/legs/r-upperleg-muscle-incr.target.gz":
        "a96b25430155374568d72b1efd12443aeb2fa0c78a11c1a4d198a03a986c088f",
    "targets/legs/l-lowerleg-muscle-incr.target.gz":
        "3b88ac764ddc456ce242ece72f7d24a0037c0eef448359b06d0327fa79a4b29c",
    "targets/legs/r-lowerleg-muscle-incr.target.gz":
        "f8b7d141649b12b4cd8c37c7606d14daac692e7abfa72cea66b79f1672d4ab2a",
    "targets/arms/l-upperarm-muscle-incr.target.gz":
        "2b1ae2af00eabddadc298fd22b8af17966f13e65931636b36c2d77d2b9540dcd",
    "targets/arms/r-upperarm-muscle-incr.target.gz":
        "24f3486b3fe48bb8127f48c2eae53e48930c32b7ae2a221ec2c9afafc60b453d",
    "targets/arms/l-lowerarm-muscle-incr.target.gz":
        "29077b022632174656b8404ae12f68f62059f2fbc774b24885ec5b7460b72992",
    "targets/arms/r-lowerarm-muscle-incr.target.gz":
        "84777a42af2cefbabcea15820c61dfd23a800d9a2583b23d063a1566052da226",
}
MATERIALS: list[tuple[str, tuple[float, float, float], float]] = [
    ("body", (0.663, 0.686, 0.706), 0.80),
]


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


def compact(v: Array, f: Array) -> tuple[Array, Array, Array]:
    """Removes unused vertices; also returns the old index of each vertex."""
    used = np.unique(f)
    m = np.full(len(v), -1, np.int64)
    m[used] = np.arange(len(used))
    return v[used], m[f], used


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
# Base mesh
# ---------------------------------------------------------------------------
def fetch(folder: str) -> None:
    """Downloads the missing files of the base mesh and checks all of them."""
    os.makedirs(folder, exist_ok=True)
    for path, wanted in FILES.items():
        file = os.path.join(folder, os.path.basename(path))
        if not os.path.exists(file):
            print("download", SOURCE + path, flush=True)
            with urllib.request.urlopen(SOURCE + path, timeout=60) as answer:
                data = answer.read()
            if hashlib.sha256(data).hexdigest() != wanted:
                raise RuntimeError(f"{path}: the download has another SHA-256 than expected")
            with open(file, "wb") as out:
                out.write(data)
        with open(file, "rb") as text:
            if hashlib.sha256(text.read()).hexdigest() != wanted:
                raise RuntimeError(f"{file}: wrong SHA-256. Delete the file and start again.")


def read_obj(path: str) -> tuple[Array, dict[str, list[list[int]]]]:
    """Vertices and the faces of every group."""
    v: list[list[float]] = []
    groups: dict[str, list[list[int]]] = {}
    faces: list[list[int]] = []
    with open(path, encoding="utf-8") as text:
        for line in text:
            part = line.split()
            if line.startswith("v "):
                v.append([float(a) for a in part[1:4]])
            elif line.startswith("g "):
                faces = groups.setdefault(part[1], [])
            elif line.startswith("f "):
                faces.append([int(a.split("/")[0]) - 1 for a in part[1:]])
    return np.array(v), groups


def read_target(path: str, n: int) -> Array:
    """Displacement of every vertex."""
    d = np.zeros((n, 3))
    with gzip.open(path, "rt", encoding="utf-8") as text:
        for line in text:
            part = line.split()
            if len(part) == 4 and not line.startswith("#"):
                d[int(part[0])] = [float(a) for a in part[1:]]
    return d


def subdivide(a: Array, f: Array) -> tuple[Array, Array]:
    """One Catmull-Clark step of a closed quad mesh; a may hold any columns.

    The old vertices keep their numbers.
    """
    n = len(a)
    side = np.stack([f, np.roll(f, -1, 1)], 2).reshape(-1, 2)
    key = side.min(1) * n + side.max(1)
    uniq, first, inv = np.unique(key, return_index=True, return_inverse=True)
    ends = side[first]
    face = a[f].mean(1)
    of = np.repeat(np.arange(len(f)), 4)

    def gather(index: Array, values: Array, size: int) -> Array:
        return np.stack([np.bincount(index, values[:, k], size)
                         for k in range(values.shape[1])], 1)

    middle = a[ends].mean(1)
    edge = 0.5 * middle + 0.25 * gather(inv, face[of], len(uniq))
    valence = np.bincount(f.ravel(), minlength=n)[:, None].astype(float)
    q = gather(f.ravel(), face[of], n) / valence
    r = gather(ends.T.ravel(), np.vstack([middle, middle]), n) / valence
    old = (q + 2 * r + (valence - 3) * a) / valence
    e = n + inv.reshape(-1, 4)
    c = n + len(uniq) + np.arange(len(f))
    quads = np.stack([np.stack([f[:, k], e[:, k], c, e[:, k - 1]], 1) for k in range(4)], 1)
    return np.vstack([old, edge, face]), quads.reshape(-1, 4)


def triangles(v: Array, f: Array) -> Array:
    """Every quad cut along its shorter diagonal."""
    p = v[f]
    a = (np.linalg.norm(p[:, 0] - p[:, 2], axis=1) <= np.linalg.norm(p[:, 1] - p[:, 3], axis=1))
    one = np.where(a[:, None], f[:, [0, 1, 2]], f[:, [0, 1, 3]])
    two = np.where(a[:, None], f[:, [0, 2, 3]], f[:, [1, 2, 3]])
    return np.stack([one, two], 1).reshape(-1, 3)


# ---------------------------------------------------------------------------
# Rotations and the new pose
# ---------------------------------------------------------------------------
def unit(a: Sequence[float]) -> Array:
    """Vector of length one."""
    q = np.asarray(a, float)
    return q / np.linalg.norm(q)


def frame(along: Sequence[float], side: Sequence[float]) -> Array:
    """Right-handed axes as columns: along, side made square to it, their cross product."""
    d = unit(along)
    s = unit(np.asarray(side) - np.dot(side, d) * d)
    return np.stack([d, s, np.cross(d, s)], 1)


def turn(axis: Sequence[float], angle: float) -> Array:
    """Rotation matrix about an axis (radians)."""
    x, y, z = unit(axis)
    k = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + math.sin(angle) * k + (1 - math.cos(angle)) * (k @ k)


def quaternion(r: Array) -> Array:
    """Unit quaternion (w, x, y, z) of a rotation matrix."""
    k = np.array([[r[0, 0] + r[1, 1] + r[2, 2], r[2, 1] - r[1, 2], r[0, 2] - r[2, 0],
                   r[1, 0] - r[0, 1]],
                  [0, r[0, 0] - r[1, 1] - r[2, 2], r[0, 1] + r[1, 0], r[0, 2] + r[2, 0]],
                  [0, 0, r[1, 1] - r[0, 0] - r[2, 2], r[1, 2] + r[2, 1]],
                  [0, 0, 0, r[2, 2] - r[0, 0] - r[1, 1]]])
    q = np.linalg.eigh(k, "U")[1][:, -1]
    return q if q[0] >= 0 else -q


def twist_angle(r: Array, axis: Sequence[float]) -> float:
    """Part of a rotation that turns about the axis."""
    q = quaternion(r)
    return 2 * math.atan2(float(np.dot(q[1:], unit(axis))), float(q[0]))


def hamilton(a: Array, b: Array) -> Array:
    """Product of quaternions (rows)."""
    w = a[..., 0] * b[..., 0] - (a[..., 1:] * b[..., 1:]).sum(-1)
    v = a[..., :1] * b[..., 1:] + b[..., :1] * a[..., 1:] + np.cross(a[..., 1:], b[..., 1:])
    return np.concatenate([w[..., None], v], -1)


def repose(v: Array, w: Array, moves: list[tuple[Array, Array]]) -> Array:
    """Moves the skin with dual quaternions: limbs keep their thickness when they twist."""
    real = np.array([quaternion(r) for r, _ in moves])
    shift = np.array([np.r_[0.0, t] for _, t in moves])
    dual = 0.5 * hamilton(shift, real)
    a, b = w @ real, w @ dual
    size = np.linalg.norm(a, axis=1, keepdims=True)
    a, b = a / size, b / size
    p = np.concatenate([np.zeros((len(v), 1)), v], 1)
    conj = a * (1, -1, -1, -1)
    return (hamilton(hamilton(a, p), conj) + 2 * hamilton(b, conj))[:, 1:]


@dataclass
class Base:
    """The base mesh with its bones, in metres."""
    v: Array
    f: Array
    w: Array                             # vertices x bones
    bones: dict[str, int]
    at: dict[str, Array]                 # heads of the bones
    eye: Array
    tip: int                             # vertex on the left nipple


def load_base(folder: str) -> Base:
    """Reads the files and applies the body shape."""
    v, groups = read_obj(os.path.join(folder, "base.obj"))
    for name, share in SHAPE:
        v = v + share * read_target(os.path.join(folder, name + ".target.gz"), len(v))
    v = v / 10.0
    with open(os.path.join(folder, "rig.default.json"), encoding="utf-8") as text:
        rig = json.load(text)
    with open(os.path.join(folder, "weights.default.json"), encoding="utf-8") as text:
        weights = json.load(text)["weights"]
    at = {}
    for name, bone in rig.items():
        cube = bone["head"].get("cube_name")
        if cube:
            at[name] = v[np.unique(np.array(groups[cube]))].mean(0)
    eyes = np.array(groups["helper-l-eye"] + groups["helper-r-eye"])
    f = np.vstack([np.array(groups["body"]), eyes])
    bones = {name: i for i, name in enumerate(weights)}
    w = np.zeros((len(v), len(bones)))
    for name, rows in weights.items():
        for i, share in rows:
            w[int(i), bones[name]] = share
    w[np.unique(eyes)] = 0
    w[np.unique(eyes), bones["head"]] = 1
    used = np.unique(f)
    new = np.full(len(v), -1)
    new[used] = np.arange(len(used))
    w = w[used]
    w /= w.sum(1, keepdims=True)
    tip = int(new[rig["breast.L"]["tail"]["vertex_index"]])
    return Base(v[used], new[f], w, bones, at, np.isin(used, eyes), tip)


ARM_TILT = math.radians(9.0)
ARM_DIR = np.array([math.sin(ARM_TILT), -math.cos(ARM_TILT), 0.0])


def stand(b: Base) -> dict[str, Array]:
    """Brings the figure from the A-pose to the bind pose. Returns the joint positions."""
    at = b.at
    move: dict[str, tuple[Array, Array]] = {}

    def about(name: str, r: Array, old: Array, new: Array) -> None:
        move[name] = (r, new - r @ old)

    def go(name: str, p: Array) -> Array:
        return move[name][0] @ p + move[name][1]

    # --- arm
    s0, e0, h0 = at["upperarm01.L"], at["lowerarm01.L"], at["wrist.L"]
    c0, c1 = at["clavicle.L"], at["shoulder01.L"]
    about("clavicle", turn((0, 0, 1), math.radians(-3.0)), c0, c0)
    about("shoulder01", turn((0, 0, 1), math.radians(-8.0)), c1, go("clavicle", c1))
    s1 = go("shoulder01", s0) + (-0.031, 0.0, -0.006)
    hinge = np.cross(e0 - s0, h0 - e0)
    inwards = np.array([-1.0, 0.0, 0.0])
    upper = frame(ARM_DIR, inwards) @ frame(e0 - s0, hinge).T
    tw = twist_angle(upper, ARM_DIR)
    about("upperarm01", turn(ARM_DIR, -0.6 * tw) @ upper, s0, s1)
    about("upperarm02", upper, s0, s1)
    e1 = go("upperarm02", e0)
    bent = turn((1, 0, 0), math.radians(-5.0)) @ ARM_DIR
    lower = frame(bent, inwards) @ frame(h0 - e0, hinge).T
    across = at["finger2-1.L"] - at["finger5-1.L"]
    hand = frame((0.10, -0.99, 0.10), (0.02, 0.0, 1.0)) @ frame(at["finger3-1.L"] - h0,
                                                                   across).T
    tw = twist_angle(hand @ lower.T, bent)
    about("lowerarm01", turn(bent, 0.25 * tw) @ lower, e0, e1)
    about("lowerarm02", turn(bent, 0.75 * tw) @ lower, e0, e1)
    h1 = lower @ (h0 - e0) + e1
    about("hand", hand, h0, h1)
    palm = np.cross(hand @ unit(at["finger3-1.L"] - h0), hand @ unit(across))
    inside = palm if palm[0] < 0 else -palm
    for k in range(1, 6):
        parent, chain = "hand", [at[f"finger{k}-{i}.L"] for i in (1, 2, 3)]
        r = hand
        along = hand @ unit(chain[1] - chain[0])
        middle = hand @ unit(at["finger3-2.L"] - at["finger3-1.L"])
        flat = along - np.dot(along, inside) * inside
        gap = math.atan2(float(np.dot(np.cross(flat, middle), inside)), float(np.dot(flat, middle)))
        r = turn(inside, (0.45 if k == 1 else 0.75) * gap) @ r
        for i, curl in enumerate((3, 6, 6) if k == 1 else (4 + k, 13, 8)):
            along = r @ unit(chain[1] - chain[0])
            r = turn(np.cross(along, inside), math.radians(curl)) @ r
            old = chain[i]
            new = go(parent, old)
            parent = f"finger{k}-{i + 1}"
            about(parent, r, old, new)
    # --- eyelids, closed about the centre of the eye
    for lid, angle in (("orbicularis03", LID[0]), ("orbicularis04", LID[1])):
        about(lid, turn((1, 0, 0), math.radians(angle)), at["eye.L"], at["eye.L"])
    # --- leg
    p0, a0 = at["upperleg01.L"], at["foot.L"]
    k0 = at["lowerleg01.L"] + (0.0, -0.004, -0.016)     # to the lateral epicondyle
    toes = (at["toe3-1.L"] - a0) * (1, 0, 1)
    out = np.array([math.sin(math.radians(7)), 0, math.cos(math.radians(7))])
    down = np.array([-0.022, -1.0, 0.0])
    thigh = frame(down, out) @ frame(k0 - p0, toes).T
    about("upperleg01", turn(down, -0.5 * twist_angle(thigh, down)) @ thigh, p0, p0)
    about("upperleg02", thigh, p0, p0)
    k1 = go("upperleg02", k0)
    about("lowerleg", frame((-0.016, -1.0, 0.0), out) @ frame(a0 - k0, toes).T, k0, k1)
    a1 = go("lowerleg", a0)
    about("foot", turn((0, 1, 0), math.atan2(out[0], out[2]) - math.atan2(toes[0], toes[2])),
          a0, a1)

    def pick(stem: str) -> tuple[Array, Array]:
        if stem in move:
            return move[stem]
        for start, key in (("lowerleg", "lowerleg"), ("toe", "foot"), ("wrist", "hand"),
                           ("finger", "hand"), ("metacarpal", "hand")):
            if stem.startswith(start):
                return move[key]
        return np.eye(3), np.zeros(3)

    m = np.diag([-1.0, 1.0, 1.0])
    moves = []
    for bone in b.bones:
        r, t = pick(bone[:-2] if bone[-2:] in (".L", ".R") else bone)
        moves.append((m @ r @ m, m @ t) if bone.endswith(".R") else (r, t))
    b.v = repose(b.v, b.w, moves)
    low = b.v[:, 1].min()
    k = STATURE / (b.v[:, 1].max() - low)
    base = np.array([0.0, low, p0[2]])
    b.v = (b.v - base) * k
    joints = {"pelvis": np.array([0.0, p0[1] + 0.04, p0[2]]), "spine": at["spine03"],
              "chest": at["spine02"], "neck": at["neck01"], "head": at["head"], "thigh_l": p0,
              "shank_l": k1, "foot_l": a1, "toe_l": go("foot", at["toe3-1.L"]),
              "upper_arm_l": s1, "forearm_l": e1, "hand_l": h1}
    return {name: (p - base) * k for name, p in joints.items()}


def merged_weights(b: Base) -> Array:
    """The bones of the base mesh -> the joints of the program."""
    w = np.zeros((len(b.v), len(JOINT_TREE)))
    middle = {"root": "pelvis", "pelvis": "pelvis", "spine05": "pelvis", "spine04": "spine",
              "spine03": "spine", "spine02": "chest", "spine01": "chest", "breast": "chest",
              "clavicle": "chest", "neck01": "neck", "neck02": "neck", "neck03": "neck"}
    limb = {"upperarm": "upper_arm", "lowerarm": "forearm", "wrist": "hand", "finger": "hand",
            "metacarpal": "hand", "upperleg": "thigh", "lowerleg": "shank", "foot": "foot",
            "toe": "toe"}
    for bone, i in b.bones.items():
        stem = bone[:-2] if bone[-2:] in (".L", ".R") else bone
        side = "_l" if bone.endswith(".L") else "_r"
        if stem == "shoulder01":
            w[:, J["upper_arm" + side]] += 0.45 * b.w[:, i]
            w[:, J["chest"]] += 0.55 * b.w[:, i]
            continue
        to = middle.get(stem, "head")
        for start, name in limb.items():
            if stem.startswith(start):
                to = name + side
        w[:, J[to]] += b.w[:, i]
    return w


# ---------------------------------------------------------------------------
# Sculpting: clay and crease strokes on the skin
# ---------------------------------------------------------------------------
ARM = [J["upper_arm_l"], J["forearm_l"], J["hand_l"]]


def joint(name: str) -> Array:
    """Position of a joint in the bind pose."""
    return np.array(JOINTS[J[name]][2])


class Skin:
    """Finds points on the left half of the skin by height and direction.

    Directions are degrees around the limb: 0 front, 90 outside, 180 back, 270 inside. Heights
    are centimetres above the floor; on the arm 0 is the shoulder, 1 the elbow, 2 the wrist.
    """

    def __init__(self, v: Array, w: Array) -> None:
        self.v = v
        self.arm = w[:, ARM].sum(1)
        s, e, h = joint("upper_arm_l"), joint("forearm_l"), joint("hand_l")
        a, b = (v - s) @ (e - s) / ((e - s) @ (e - s)), (v - e) @ (h - e) / ((h - e) @ (h - e))
        self.along = np.where(a < 1, a, 1 + np.maximum(b, 0))
        self.bones = (s, e, h)

    def _pick(self, mask: Array, off: Array, down: Array, angle: float) -> Array:
        """Vertex nearest to a direction from the middle of a slice."""
        i = np.nonzero(mask & (np.abs(down) < 0.012))[0]
        lo, hi = off[i].min(0), off[i].max(0)
        q = off[i] - 0.5 * (lo + hi)
        a = math.radians(angle)
        r = np.hypot(q[:, 0], q[:, 1])
        miss = np.angle(np.exp(1j * (np.arctan2(q[:, 0], q[:, 1]) - a))) * np.maximum(r, 0.02)
        return self._mean(i, miss ** 2 + down[i] ** 2)

    def _mean(self, i: Array, miss: Array) -> Array:
        """Average of the vertices next to the place: a stroke must not jump between them."""
        share = np.exp(-(miss - miss.min()) / 0.005 ** 2)
        return share @ self.v[i] / share.sum()

    def leg(self, y: float, angle: float) -> Array:
        """Point on the leg."""
        return self._pick((self.arm < 0.3) & (self.v[:, 0] > 0), self.v[:, [0, 2]],
                          self.v[:, 1] - y / 100, angle)

    def trunk(self, y: float, angle: float) -> Array:
        """Point on the trunk; its middle is the plane of symmetry."""
        i = np.nonzero((self.arm < 0.45) & (np.abs(self.v[:, 1] - y / 100) < 0.012))[0]
        z = self.v[i, 2]
        x, z = self.v[i, 0], z - 0.5 * (z.min() + z.max())
        a = math.radians(angle)
        miss = np.angle(np.exp(1j * (np.arctan2(x, z) - a))) * np.maximum(np.hypot(x, z), 0.02)
        return self._mean(i, miss ** 2 + (self.v[i, 1] - y / 100) ** 2)

    def upper(self, s: float, angle: float) -> Array:
        """Point on the arm."""
        p, e, h = self.bones
        a, b, t = (p, e, s) if s < 1 else (e, h, s - 1)
        d = unit(b - a)
        x = unit(np.array([1.0, 0, 0]) - d[0] * d)
        z = np.cross(x, d)
        q = self.v - (a + (b - a) * t)
        z = z if z[2] > 0 else -z
        return self._pick(self.arm > 0.35, np.stack([q @ x, q @ z], 1), q @ d, angle)


def strokes(skin: Skin) -> list[tuple[str, Array, float, float, float]]:
    """Muscles, tendons, bones and the furrows between them: region, curve, radius, height."""
    out: list[tuple[str, Array, float, float, float]] = []

    def add(region: str, pts: Sequence[tuple[float, float]], r: float, h: float,
            sharp: float = 2.0) -> None:
        find = {"leg": skin.leg, "trunk": skin.trunk, "arm": skin.upper}[region]
        line = np.array(pts, float)
        if len(line) == 2:
            line = np.linspace(line[0], line[1], 6)
        elif len(line) > 2:
            line = smooth_curve(line, 6 * len(line))
        curve = np.array([find(*p) for p in line])
        if len(curve) > 2:
            curve[1:-1] = 0.25 * curve[:-2] + 0.5 * curve[1:-1] + 0.25 * curve[2:]
        out.append((region, curve, r / 100, h / 100, sharp))

    # --- quadriceps
    add("leg", [(92, 16), (84, 12), (76, 8), (68, 5)], 4.8, 1.05)                # rectus femoris
    add("leg", [(90, 64), (82, 60), (73, 54), (65, 48), (59, 44)], 4.4, 0.80)    # lateral head
    add("leg", [(61, 46), (57.5, 42)], 2.4, 0.40)
    add("leg", [(68, 318), (62, 320), (57, 322)], 3.2, 0.62)                     # teardrop
    add("leg", [(80, 31), (70, 27), (61, 21)], 1.5, -0.26)
    add("leg", [(76, 338), (66, 340), (60, 340)], 1.6, -0.14)
    add("leg", [(58, 0)], 2.4, -0.12)
    # --- hip, iliotibial band
    add("leg", [(88, 92), (78, 96), (68, 98), (59, 98)], 1.9, -0.42)
    add("leg", [(94.5, 88)], 2.4, 0.22)                                          # trochanter
    add("leg", [(94.5, 112), (90, 112)], 3.2, -0.42)                             # hollow behind
    add("leg", [(99, 132), (94, 145), (89, 155)], 6.0, 0.95)                     # gluteus maximus
    add("trunk", [(104, 88), (100, 82)], 4.2, 0.35)                              # medius
    add("leg", [(83.5, 205), (83, 180), (83.5, 150), (85, 128)], 1.6, -0.40)     # fold
    # --- hamstrings
    add("leg", [(80, 142), (72, 140), (64, 134), (58, 128)], 3.4, 0.95)
    add("leg", [(80, 205), (72, 208), (64, 212), (57, 216)], 3.4, 0.80)
    add("leg", [(76, 176), (66, 176), (58, 178)], 1.4, -0.28)
    add("leg", [(60, 122), (55, 118), (50, 112)], 1.30, 0.26)                    # tendons
    add("leg", [(60, 222), (55, 228), (50, 234)], 1.2, 0.30)
    add("leg", [(54, 178), (50, 178)], 2.4, -0.42)                               # hollow
    # --- knee
    add("leg", [(53.0, 2), (51.2, 2)], 2.35, 0.62, 2.6)
    add("leg", [(53.4, 42), (50.0, 44)], 1.7, -0.36)
    add("leg", [(53.4, 322), (50.0, 320)], 2.2, -0.14)
    add("leg", [(49.0, 2), (45.2, 2)], 1.40, 0.24)
    add("leg", [(44.8, 2)], 2.2, 0.18)
    add("leg", [(47.0, 100)], 1.90, 0.20)                                        # head of fibula
    add("leg", [(51.5, 88)], 2.2, 0.16)
    # --- lower leg
    add("leg", [(46, 148), (41, 146), (36, 146)], 3.0, 0.62)                     # calf, outer head
    add("leg", [(46, 212), (40, 214), (34, 212)], 3.2, 0.72)                     # inner head
    add("leg", [(45, 180), (39, 180), (33, 180)], 1.1, -0.30)
    add("leg", [(33.0, 128), (30.8, 150), (29.6, 175)], 2.1, -0.22)              # their lower end
    add("leg", [(29.4, 188), (28.6, 212), (30.0, 234)], 2.1, -0.22)
    add("leg", [(36, 112), (29, 112), (21, 116)], 2.0, 0.20)                     # soleus
    add("leg", [(44, 118), (37, 122), (30, 124)], 1.6, -0.10)
    add("leg", [(42, 62), (33, 64), (24, 66)], 1.2, -0.18)
    add("leg", [(43, 34), (36, 32), (28, 26), (20, 14)], 1.9, 0.42)              # shin muscle
    add("leg", [(43, 350), (33, 348), (20, 345)], 0.9, 0.20)
    add("leg", [(26, 180), (18, 180), (11, 180), (6, 180)], 1.15, 0.42)          # Achilles tendon
    add("leg", [(21, 142), (14, 140), (8.5, 138)], 1.7, -0.42)
    add("leg", [(21, 218), (14, 220), (8.5, 222)], 1.7, -0.42)
    add("leg", [(6.8, 92)], 1.45, 0.38, 2.4)
    add("leg", [(8.2, 272)], 1.6, 0.34, 2.4)
    # --- shoulder and upper arm
    add("arm", [(0.02, 70), (0.22, 82), (0.42, 90)], 3.6, 0.50)                  # deltoid
    add("arm", [(0.10, 22), (0.30, 45), (0.50, 74)], 1.35, -0.42)
    add("arm", [(0.12, 160), (0.32, 135), (0.52, 105)], 1.35, -0.42)
    add("arm", [(0.34, 150), (0.52, 145), (0.70, 142)], 2.3, 0.60)               # triceps
    add("arm", [(0.34, 205), (0.52, 208), (0.70, 205)], 2.3, 0.45)
    add("arm", [(0.70, 178), (0.92, 180)], 2.0, -0.20)
    add("arm", [(0.42, 6), (0.60, 4), (0.78, 2)], 2.4, 0.60)                     # biceps
    add("arm", [(0.52, 78), (0.72, 72), (0.90, 62)], 1.3, -0.36)
    # --- elbow, forearm
    add("arm", [(0.99, 176)], 1.35, 0.36)
    add("arm", [(0.86, 58), (1.05, 46), (1.25, 34), (1.45, 28)], 1.9, 0.52)      # brachioradialis
    add("arm", [(1.06, 112), (1.28, 106), (1.55, 100)], 1.7, 0.36)
    add("arm", [(1.08, 80), (1.30, 70), (1.60, 62)], 1.0, -0.22)
    add("arm", [(1.12, 158), (1.45, 156), (1.80, 152)], 0.9, -0.18)
    add("arm", [(1.12, 225), (1.40, 222)], 2.2, 0.36)
    add("arm", [(1.93, 135)], 1.1, 0.24)
    # --- chest, belly
    add("trunk", [(133, 20), (131, 34)], 4.6, 0.45)
    add("trunk", [(125.5, 8), (125, 24), (127, 42), (131, 55)], 1.6, -0.36)
    add("trunk", [(138, 0), (127, 0)], 1.4, -0.24)
    add("trunk", [(120, 0), (98, 0)], 1.4, -0.24)
    add("trunk", [(119, 30), (110, 34), (99, 32)], 1.5, -0.24)
    add("trunk", [(120, 14), (110, 15), (100, 14)], 2.6, 0.26)
    for y in (116.0, 110.0):
        add("trunk", [(y, 5), (y + 0.4, 24)], 1.1, -0.18)
    for k, y in enumerate((127.0, 123.0, 119.0, 115.0)):                         # serratus
        add("trunk", [(y - 1.4, 50 + 2 * k), (y + 1.6, 78 + 2 * k)], 1.6, 0.16)
    add("trunk", [(112, 70), (107, 74), (103.5, 90)], 3.6, 0.45)                 # oblique
    add("trunk", [(114, 100), (109, 95)], 5.0, 0.32)
    add("trunk", [(98.5, 48), (100.5, 72), (101, 98), (100, 125)], 2.4, -0.14)
    # --- back
    add("trunk", [(134, 122), (126, 118), (117, 118), (109, 126)], 3.4, 0.70)    # latissimus
    add("trunk", [(124, 162), (114, 160), (104, 160)], 2.6, 0.62)                # erector spinae
    add("trunk", [(140, 180), (126, 180), (112, 180), (101, 180)], 1.6, -0.55)
    add("trunk", [(138, 150), (131, 146)], 3.6, 0.45)                            # shoulder blade
    add("trunk", [(133, 168), (126, 158)], 1.4, -0.24)
    return out


def carve(v: Array, n: Array, w: Array, marks: list[tuple[str, Array, float, float, float]]
          ) -> Array:
    """Height of all strokes at every vertex, to be moved along the normal."""
    arm = smoothstep(0.25, 0.75, w[:, ARM].sum(1))
    lift = np.zeros(len(v))
    for region, curve, r, h, sharp in marks:
        lo, hi = curve.min(0) - 2.3 * r, curve.max(0) + 2.3 * r
        i = np.nonzero(((v > lo) & (v < hi)).all(1))[0]
        dist, at, length = to_curve(v[i], curve)
        a = h * np.exp(-1.4 * (dist / r) ** sharp)
        if length > 2.2 * r:                               # the brush fades in and out
            fade = min(0.40 * length, 4.0 * r)
            a *= 0.15 + 0.85 * smoothstep(0.0, fade, np.minimum(at, length - at))
        if region != "leg":
            a *= arm[i] if region == "arm" else 1 - arm[i]
        lift[i] += a
    return lift


def to_curve(v: Array, curve: Array) -> tuple[Array, Array, float]:
    """Distance to a curve, position along it and its length."""
    best, at, start = np.full(len(v), np.inf), np.zeros(len(v)), 0.0
    if len(curve) == 1:
        return np.linalg.norm(v - curve[0], axis=1), at, 0.0
    for a, b in zip(curve[:-1], curve[1:]):
        step = float(np.linalg.norm(b - a))
        t = np.clip((v - a) @ (b - a) / max(step * step, 1e-12), 0, 1)
        d = np.linalg.norm(v - a - t[:, None] * (b - a), axis=1)
        at = np.where(d < best, start + t * step, at)
        best = np.minimum(best, d)
        start += step
    return best, at, start


# ---------------------------------------------------------------------------
# Muscles that swell
# ---------------------------------------------------------------------------
# number, peak in millimetres, region, middle line, reach in centimetres
BELLIES: list[tuple[int, float, str, list[tuple[float, float]], float]] = [
    (1, 8.0, "leg", [(84, 22), (76, 24), (68, 24), (61, 24)], 8.5),
    (1, 6.5, "leg", [(66, 318), (60, 320)], 5.0),
    (2, 6.0, "leg", [(79, 165), (71, 168), (62, 170)], 8.0),
    (3, 7.0, "leg", [(43, 180), (38, 182), (32, 180)], 7.5),
    (4, 7.0, "leg", [(97, 135), (92, 145), (88, 152)], 9.5),
    (5, 9.0, "arm", [(0.48, 8), (0.62, 6), (0.76, 4)], 5.0),
    (6, 5.0, "arm", [(0.05, 70), (0.24, 82), (0.38, 90)], 6.5),
]


def swelling(v: Array, w: Array, skin: Skin) -> tuple[Array, Array]:
    """Muscle number and swell (255 = 20 mm) of every vertex.

    The fields are bells with an end. Where two meet, the stronger one counts with what it has
    more than the other: it is 0 on the border between the numbers, so no step appears.
    """
    arm = smoothstep(0.25, 0.75, w[:, ARM].sum(1))
    field = np.zeros((7, len(v)))
    for number, peak, region, line, reach in BELLIES:
        find = skin.leg if region == "leg" else skin.upper
        curve = np.array([find(*p) for p in smooth_curve(line, 12)])
        d = to_curve(v, curve)[0] / (reach / 100)
        bell = peak * np.clip(1 - d * d, 0, 1) ** 2 * (arm if region == "arm" else 1 - arm)
        field[number] = np.maximum(field[number], bell)
    order = np.sort(field[1:], axis=0)
    most = order[-1] - order[-2]
    swell = np.round(most / 20.0 * 255).astype(np.uint8)
    return np.where(swell > 0, field.argmax(0), 0).astype(np.uint8), swell


# ---------------------------------------------------------------------------
# Skin of the left half
# ---------------------------------------------------------------------------
def soften(b: Base, w: Array) -> None:
    """Removes nipples and navel edge: smooth brush on the base mesh."""
    tri = triangles(b.v, b.f)
    d = np.linalg.norm(b.v * np.where(b.v[:, :1] < 0, (-1, 1, 1), 1) - b.v[b.tip], axis=1)
    b.v = edge_smooth(b.v, tri, 500, 0.6, smoothstep(0.048, 0.034, d), False)
    navel = np.linalg.norm((b.v - (0, 1.075, 0.12)) * (1, 1, 0.5), axis=1)
    b.v = edge_smooth(b.v, tri, 4, 0.5, smoothstep(0.05, 0.02, navel), False)


def sculpt(b: Base) -> dict[str, Array]:
    """Dense left half with the strokes: v, f, n, w, shade. Its border lies on x = 0."""
    w = merged_weights(b)
    soften(b, w)
    a, f = np.hstack([b.v, w, b.eye[:, None]]), b.f
    for _ in range(2):
        a, f = subdivide(a, f)
    half = (a[f, 0].mean(1) > 0)
    f = triangles(a[:, :3], f[half])
    a, f, _ = compact(a, f)
    v, w, eye = a[:, :3].copy(), a[:, 3:-1], a[:, -1] > 0.5
    v[boundary(f), 0] = 0.0
    skin = Skin(v.copy(), w)
    n = vertex_normals(edge_smooth(v, f, 6, 0.5, None, False), f)
    lift = carve(v, n, w, strokes(skin))
    v = v + n * lift[:, None]
    v[boundary(f), 0] = 0.0
    n = vertex_normals(v, f)
    n[boundary(f), 0] = 0.0
    n = np.where(np.abs(n).max(1, keepdims=True) > 1e-6, n, (0.0, 0.0, 1.0))
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    muscle, swell = swelling(v, w, Skin(v, w))
    return {"v": v, "f": f, "n": n, "w": w, "muscle": muscle, "swell": swell, "eye": eye,
            "shade": 1.0 + np.clip(18.0 * lift, -0.10, 0.0)}


def edge_wanted(v: Array, w: Array) -> Array:
    """Length of the edges of the final mesh by place (centimetres)."""
    x, y, z = v.T * 100
    size = np.full(len(v), 1.0)

    def at_most(length: float, where: Array) -> None:
        np.minimum(size, 1.0 + (length - 1.0) * np.clip(where, 0, 1), out=size)

    at_most(0.75, (y < 90) * 1.0)
    at_most(0.70, w[:, ARM].sum(1))
    at_most(0.65, smoothstep(3.5, 1.5, x) * (y > 90))      # the outline in the side view
    at_most(0.55, smoothstep(39, 45, y) * smoothstep(64, 58, y))
    at_most(0.55, w[:, J["head"]])
    at_most(0.36, w[:, J["hand_l"]])
    at_most(0.40, smoothstep(8, 13, z) * smoothstep(9, 6, y))
    at_most(0.36, w[:, J["head"]] * smoothstep(9, 12, z) * smoothstep(1.0, 3.0, y - 150))
    return size


def build_skin(dense: dict[str, Array], count: int) -> dict[str, Array]:
    """Left half with the final number of triangles."""
    v, f = dense["v"] * 100, dense["f"]
    keep = np.clip(0.22 / edge_wanted(dense["v"], dense["w"]), 0.0, 1.0)
    for less in range(0, 500, 50):                         # the reduction may pinch an edge
        p, g = reduce_mesh(v, f, count - less, keep)
        if clean(g):
            break
    p[boundary(g), 0] = 0.0
    p, g, _ = compact(p, g[(p[g, 0] != 0.0).any(1)])       # nothing flat on the border
    out = {"v": p / 100, "f": g}
    facing = vertex_normals(p, g)
    kd = KDTree(len(v))
    for i, q in enumerate(v):
        kd.insert(q, i)
    kd.balance()

    def take(name: str) -> Array:
        q = dense[name].astype(float)
        return (q[near] * (share[..., None] if q.ndim == 2 else share)).sum(1)

    part = np.zeros(len(v), bool)
    near, share = nearest(kd, dense["n"], part, p, facing, np.zeros(len(p), bool))
    p[:, 1] = np.where(p[:, 1] < 0.12, 0.0, p[:, 1])       # flat soles
    out["v"] = p / 100
    out["w"] = settle(take("w"), out["v"], g)
    # now it is known what is arm: skin that only touches does not count any more
    part = dense["w"][:, ARM].sum(1) > 0.5
    near, share = nearest(kd, dense["n"], part, p, facing, out["w"][:, ARM].sum(1) > 0.5)
    for name in ("n", "shade", "swell"):
        out[name] = take(name)
    out["muscle"] = dense["muscle"][near[:, 0]]
    out["n"][p[:, 0] == 0.0, 0] = 0.0
    out["n"][np.abs(out["n"]).max(1) < 1e-6] = (0.0, 0.0, 1.0)
    out["n"] /= np.linalg.norm(out["n"], axis=1, keepdims=True)
    out["swell"] = np.where(out["muscle"] > 0, np.round(out["swell"]), 0)
    ends = np.where(out["swell"] > 0, out["muscle"], 0)[g]
    meet = np.unique(g[(ends.min(1) != ends.max(1)) & (np.sort(ends, 1)[:, 1] > 0)
                       & (np.where(ends == 0, 9, ends).min(1) != ends.max(1))])
    out["swell"][meet] = 0                                 # two numbers never share an edge
    out["muscle"] = np.where(out["swell"] > 0, out["muscle"], 0)
    return out


def settle(w: Array, v: Array, f: Array) -> Array:
    """Only what hangs together with the arm keeps arm weights, whatever the hand touches."""
    e = np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    some = w[:, ARM].sum(1) > 0.04
    inner = e[some[e[:, 0]] & some[e[:, 1]]]
    lab = np.arange(len(w))
    while True:
        new = lab.copy()
        low = np.minimum(lab[inner[:, 0]], lab[inner[:, 1]])
        np.minimum.at(new, inner[:, 0], low)
        np.minimum.at(new, inner[:, 1], low)
        new = new[new]
        if (new == lab).all():
            break
        lab = new
    real = some & (lab == np.bincount(lab[some]).argmax())
    w = w.copy()
    w[np.ix_(~real, ARM)] = 0.0
    free = real & (v[:, 1] < joint("forearm_l")[1] + 0.06)
    w[np.ix_(free, [i for i in range(w.shape[1]) if i not in ARM])] = 0.0
    lost = w.sum(1) < 0.2
    while lost.any():                                      # their own weights were all foreign
        out = e[lost[e[:, 0]] & ~lost[e[:, 1]]]
        total = np.zeros_like(w)
        np.add.at(total, out[:, 0], w[out[:, 1]])
        done = np.unique(out[:, 0])
        w[done] = total[done]
        lost[done] = False
    w /= w.sum(1, keepdims=True)
    count = np.bincount(e[:, 0], minlength=len(w))[:, None]
    for _ in range(40):                                    # islands under the arm pit wear off
        mean = np.zeros_like(w)
        np.add.at(mean, e[:, 0], w[e[:, 1]])
        mean /= count
        odd = np.abs((mean - w)[:, ARM].sum(1)) > 0.12
        if not odd.any():
            break
        w[odd] = mean[odd]
    return w


def nearest(kd: KDTree, n: Array, part: Array, target: Array, facing: Array,
            target_part: Array) -> tuple[Array, Array]:
    """The three nearest dense vertices and their shares (inverse distance).

    Only skin of the same part that faces the same way counts: a finger must not learn from the
    thigh it touches.
    """
    index, share = np.zeros((len(target), 3), int), np.zeros((len(target), 3))
    for i, p in enumerate(target):
        for count in (24, 200, 1500):                      # more where another part is nearer
            found = kd.find_n(p, count)
            same = [q for q in found
                    if part[q[1]] == target_part[i] and float(n[q[1]] @ facing[i]) > 0.6]
            if len(same) >= 3:
                break
        for k, (_, j, d) in enumerate((same if len(same) >= 3 else found)[:3]):
            index[i, k], share[i, k] = j, 1.0 / (d + 0.02)
    return index, share / share.sum(1, keepdims=True)


# ---------------------------------------------------------------------------
# Weights
# ---------------------------------------------------------------------------
def joint_weights(v: Array, w: Array) -> Array:
    """The base mesh says what belongs to arm and head; the bends of the joints are new.

    The band of a hinge lies on the stretched side: linear blending keeps the volume there.
    """
    x, y, z = v.T
    out = np.zeros_like(w)
    arm = w[:, ARM].sum(1)
    e, h = joint("forearm_l"), joint("hand_l")
    d, g = unit(e - joint("upper_arm_l")), unit(h - e)
    s, t, front = (v - e) @ d, (v - h) @ g, z - e[2]
    at = spline([-0.045, 0.0, 0.04], [-0.018, -0.006, 0.0], front)
    half = spline([-0.045, 0.0, 0.04], [0.038, 0.030, 0.026], front)
    fore = smoothstep(at - half, at + half, s)
    hand = smoothstep(-0.034, 0.034, t)
    out[:, J["upper_arm_l"]] = arm * (1 - fore)
    out[:, J["forearm_l"]] = arm * fore * (1 - hand)
    out[:, J["hand_l"]] = arm * fore * hand
    rest = 1 - arm
    hip, knee, ankle = joint("thigh_l")[1], joint("shank_l")[1], joint("foot_l")[1]
    edge = hip + spline([-0.13, -0.08, 0.0, 0.07, 0.12],
                        [-0.105, -0.090, -0.030, 0.010, 0.016], z)
    half = spline([-0.13, 0.0, 0.12], [0.055, 0.064, 0.110], z)
    thigh = smoothstep(edge + half, edge - half, y) * rest
    at = knee + spline([-0.06, 0.0, 0.065], [0.000, 0.008, 0.026], z)
    half = spline([-0.06, 0.0, 0.065], [0.028, 0.036, 0.052], z)
    shank = smoothstep(at + half, at - half, y)
    at = ankle + spline([-0.05, 0.0, 0.05], [0.010, 0.004, 0.012], z)
    foot = smoothstep(at + 0.036, at - 0.036, y)
    toe = smoothstep(-0.016, 0.016, z - joint("toe_l")[2])
    left = 0.5 + 0.5 * smoothstep(0.0, 0.028, x)
    out[:, J["thigh_l"]] = thigh * (1 - shank) * left
    out[:, J["thigh_r"]] = thigh * (1 - shank) * (1 - left)
    out[:, J["shank_l"]] = thigh * shank * (1 - foot)
    out[:, J["foot_l"]] = thigh * shank * foot * (1 - toe)
    out[:, J["toe_l"]] = thigh * shank * foot * toe
    rest = rest - thigh
    top = w[:, J["head"]] + w[:, J["neck"]]
    share = w[:, J["head"]] / np.maximum(top, 1e-9)
    low, mid = smoothstep(1.02, 1.15, y), smoothstep(1.15, 1.29, y)
    out[:, J["pelvis"]] += rest * (1 - low)
    rest = rest * low
    out[:, J["spine"]] += rest * (1 - mid)
    rest = rest * mid
    top = np.clip(top / np.maximum(1 - arm, 1e-9), 0, 1)
    out[:, J["chest"]] += rest * (1 - top)
    out[:, J["neck"]] += rest * top * (1 - share)
    out[:, J["head"]] += rest * top * share
    return out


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


@dataclass
class Model:
    """The arrays of the file."""
    p: Array
    n: Array
    j: Array
    w: Array
    o: Array
    muscle: Array
    swell: Array
    f: Array


def assemble(half: dict[str, Array], rays: int) -> Model:
    """Weights, mirror image and occlusion."""
    v, f, n = half["v"], half["f"], half["n"]
    w = joint_weights(v, half["w"])
    w = relax(w, v, f, joint("upper_arm_l") + (-0.02, -0.03, 0.0), 0.17, 16)
    w = relax(w, v, f, joint("thigh_l"), 0.23, 30)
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

    def both(a: Array) -> Array:
        return np.concatenate([a, a[~seam]])

    idx, q = quantise(full_w)
    return Model(full_v.astype(np.float32), full_n.astype(np.float32), idx, q,
                 np.round(both(occ) * 255).astype(np.uint8),
                 both(half["muscle"]).astype(np.uint8), both(half["swell"]).astype(np.uint8),
                 full_f.astype(np.uint32))


def write_kgm(path: str, m: Model) -> None:
    """Writes the file described in README.md."""
    rec = np.zeros(len(m.p), np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("j", "u1", 4),
                                       ("w", "u1", 4), ("m", "u1"), ("o", "u1"),
                                       ("muscle", "u1"), ("swell", "u1")]))
    rec["p"], rec["n"], rec["j"], rec["w"], rec["o"] = m.p, m.n, m.j, m.w, m.o
    rec["muscle"], rec["swell"] = m.muscle, m.swell
    with open(path, "wb") as out:
        out.write(struct.pack("<4s5I", b"KGM1", 1, len(MATERIALS), len(JOINTS), len(m.p), m.f.size))
        for name, rgb, rough in MATERIALS:
            out.write(struct.pack("<16s4f", name.encode("ascii"), *rgb, rough))
        for name, parent, pos in JOINTS:
            out.write(struct.pack("<24si3f", name.encode("ascii"), parent, *pos))
        out.write(rec.tobytes())
        out.write(m.f.astype("<u4").tobytes())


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
    check(len(data) < 6 * 1024 * 1024, f"file too big: {len(data)}")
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
    check(int(raw[:, 32].max()) < nm, "material")
    share = np.zeros((nv, nj), int)
    np.add.at(share, (np.arange(nv)[:, None], raw[:, 24:28]), raw[:, 28:32].astype(int))
    legs = [i for n, i in J.items() if n[:-2] in ("thigh", "shank", "foot", "toe")]
    arms = [i for n, i in J.items() if n[:-2] in ("upper_arm", "forearm", "hand")]
    both = (share[:, legs].sum(1) > 0) & (share[:, arms].sum(1) > 0)
    check(not both.any(), f"{int(both.sum())} vertices hang on a leg and on an arm")
    muscle, swell = raw[:, 34], raw[:, 35]
    check(int(muscle.max()) <= 6 and bool(((muscle == 0) == (swell == 0)).all()), "muscles")
    ends = muscle[f]
    step = (ends.min(1) != ends.max(1)) & (ends.min(1) > 0)
    check(int(np.where(step[:, None], swell[f], 0).max()) <= 12, "step between two muscles")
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
    check(len(largest_piece(v, f)[1]) > 0.98 * len(f), "loose pieces other than the eyeballs")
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
    """Options: --source folder (files of the base mesh), --triangles n (of one half), --rays n,
    --out file, --no-blend."""
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []

    def option(name: str, default: str) -> str:
        return args[args.index(name) + 1] if name in args else default

    bpy.ops.wm.read_factory_settings(use_empty=True)
    t = time.time()
    folder = option("--source", os.path.join(HERE, "..", "..", "build", "mpfb"))
    fetch(folder)
    base = load_base(folder)
    at = stand(base)
    for name, parent in JOINT_TREE:
        p = at[name[:-2] + "_l"] * (-1, 1, 1) if name.endswith("_r") else at[name]
        JOINTS.append((name, parent, tuple(float(a) for a in p)))
    dense = sculpt(base)
    print(f"sculpted: {time.time() - t:.0f} s, {len(dense['v'])} vertices", flush=True)
    model = assemble(build_skin(dense, int(option("--triangles", "58000"))),
                     int(option("--rays", "128")))
    print(f"assembled: {time.time() - t:.0f} s, {len(model.p)} vertices, {len(model.f)} triangles")
    out = option("--out", os.path.join(HERE, "character.kgm"))
    part = out + ".part"
    write_kgm(part, model)
    problems = validate(part)
    if problems:                                           # the old figure stays in place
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
