"""
C Types Shared by the Modules That Call libkg

Mirrors ``kg_side_t`` and ``kg_landmark_t`` (core/include/kg/body.h) and ``kg_vec3_t``
(core/include/kg/vec3.h), with the conversions from and to the tuples used in Python. Part of
the temporary bridge, see shared/libkg.py.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
from typing import Any, Optional, Sequence, Tuple

LANDMARK_COUNT = 33
SIDES = {"left": 0, "right": 1}  # kg_side_t
SIDE_NONE = -1


class CVec3(ctypes.Structure):
    """kg_vec3_t"""
    _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double), ("z", ctypes.c_double)]

    def as_tuple(self) -> Tuple[float, float, float]:
        return (self.x, self.y, self.z)


class CLandmark(ctypes.Structure):
    """kg_landmark_t"""
    _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double), ("z", ctypes.c_double),
                ("visibility", ctypes.c_double)]

    def as_tuple(self) -> Tuple[float, float, float, float]:
        return (self.x, self.y, self.z, self.visibility)


CLandmarks = CLandmark * LANDMARK_COUNT


def c_landmarks(landmarks: Optional[Sequence[Sequence[float]]]) -> Optional[Any]:
    """The 33 landmarks as a C array; None if there are none or too few."""
    if landmarks is None or len(landmarks) < LANDMARK_COUNT:
        return None
    return CLandmarks(*(CLandmark(*map(float, lm[:4])) for lm in landmarks[:LANDMARK_COUNT]))
