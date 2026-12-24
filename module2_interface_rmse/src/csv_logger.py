"""
CSV Data Logger Module — Synchronized Session Disk Exporter

Handles timestamped CSV session creation, buffered row writing,
and safe file closure for synchronized dual-modal kinematics records. The
file name and the rows are written by libkg (core/src/session_csv.c, see
shared/libkg.py).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import ctypes
from datetime import datetime
from pathlib import Path
from typing import Any, Dict, Optional, TextIO

from shared import libkg

from .kg_types import SIDE_NONE, SIDES

_ENCODER_DECIMALS = 4  # KG_SESSION_CSV_DESKTOP_DECIMALS
_ROW_MAX = 256  # KG_SESSION_CSV_ROW_MAX


class _Row(ctypes.Structure):
    """kg_session_row_t"""
    _fields_ = [("timestamp_ms", ctypes.c_uint32), ("seq", ctypes.c_uint32),
                ("left_count", ctypes.c_int32), ("right_count", ctypes.c_int32),
                ("left_angle", ctypes.c_double), ("right_angle", ctypes.c_double),
                ("camera_side", ctypes.c_int), ("camera_angle", ctypes.c_double),
                ("camera_ankle", ctypes.c_double), ("visibility", ctypes.c_double),
                ("valid", ctypes.c_bool)]


class _Time(ctypes.Structure):
    """kg_session_time_t"""
    _fields_ = [(name, ctypes.c_int)
                for name in ("year", "month", "day", "hour", "minute", "second")]


_csv_row = libkg.function("kg_session_csv_row", ctypes.c_int, ctypes.POINTER(_Row), ctypes.c_int,
                          ctypes.c_char_p, ctypes.c_size_t)
_file_name = libkg.function("kg_session_file_name", ctypes.c_int, ctypes.POINTER(_Time),
                            ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t)
_file_label = libkg.function("kg_file_label", ctypes.c_int, ctypes.c_char_p, ctypes.c_char_p,
                             ctypes.c_size_t)


def _text(status: int, buffer: Any) -> str:
    if status != libkg.KG_OK:
        raise ValueError(f"libkg could not write the text (status {status})")
    return buffer.value.decode("utf-8")


def file_label(text: str) -> str:
    """``text`` with "-" for the characters Windows does not allow in a file name."""
    raw = text.encode("utf-8")
    buffer = ctypes.create_string_buffer(len(raw) + 1)
    return _text(_file_label(raw, buffer, len(buffer)), buffer)


def _number(value: Any) -> float:
    """An angle as the caller formatted it; an empty cell is NaN."""
    return float(value) if value not in ("", None) else float("nan")


class CSVLogger:
    """
    Session CSV recorder with buffered disk flushing and header management.

    Output schema:
        timestamp_ms, seq, left_count, right_count,
        left_angle, right_angle, camera_side, camera_angle, camera_ankle,
        visibility, valid_flag

    One row per encoder packet (50 Hz). The camera columns hold the most
    recent camera sample if it is at most 50 ms old (empty otherwise);
    valid_flag is 1 when that camera knee angle is valid. camera_side is the
    leg the camera measured ('left' / 'right'); camera_ankle is the ankle
    angle (+ dorsiflexion / - plantarflexion).
    """

    FIELDNAMES = [
        "timestamp_ms",
        "seq",
        "left_count",
        "right_count",
        "left_angle",
        "right_angle",
        "camera_side",
        "camera_angle",
        "camera_ankle",
        "visibility",
        "valid_flag",
    ]

    def __init__(self, output_dir: str = "recordings") -> None:
        self.output_dir = Path(output_dir)
        self.output_dir.mkdir(parents=True, exist_ok=True)
        self._file: Optional[TextIO] = None
        self._row_count = 0

    def start_session(self, subject_id: str = "SUBJ_01", task_name: str = "SQUAT") -> Path:
        """
        Opens a new recording file and writes its header row.

        The name follows the issue_10 convention
        ``session_YYYYMMDD_HHMMSS_<subject_id>_<task_name>.csv``, so a
        session is identifiable from the file name alone. Characters a file
        name cannot have become "-" (``file_label``). Rows end with CR LF on
        every system, so ``newline=""`` keeps Python from adding another CR.

        Args:
            subject_id: Participant code, e.g. ``SUBJ_01``.
            task_name: Movement task, e.g. ``SQUAT`` or ``BENCH``.

        Returns:
            Path of the file that was opened.
        """
        now = datetime.now()
        subject, task = subject_id.encode("utf-8"), task_name.encode("utf-8")
        buffer = ctypes.create_string_buffer(len(subject) + len(task) + 64)
        started = _Time(now.year, now.month, now.day, now.hour, now.minute, now.second)
        file_path = self.output_dir / _text(
            _file_name(started, subject, task, buffer, len(buffer)), buffer)

        self._file = open(file_path, mode="w", newline="", encoding="utf-8")
        self._file.write(",".join(self.FIELDNAMES) + "\r\n")
        self._row_count = 0
        return file_path

    def log_row(self, row_data: Dict[str, Any]) -> None:
        """
        Appends one synchronized row to the active session.

        Missing camera keys are written as empty cells, and keys that are not
        in FIELDNAMES are dropped, so a caller cannot change the column layout
        halfway through a file. The buffer is flushed every 50 rows (about
        once a second at 50 Hz): often enough that a crash loses almost
        nothing, rare enough not to stall the GUI thread on disk I/O.

        Args:
            row_data: Values keyed by column name; see FIELDNAMES.
        """
        if self._file is None:
            return
        row = _Row(row_data["timestamp_ms"], row_data["seq"], row_data["left_count"],
                   row_data["right_count"], _number(row_data["left_angle"]),
                   _number(row_data["right_angle"]),
                   SIDES.get(row_data.get("camera_side", ""), SIDE_NONE),
                   _number(row_data.get("camera_angle")), _number(row_data.get("camera_ankle")),
                   _number(row_data.get("visibility")), bool(row_data.get("valid_flag")))
        buffer = ctypes.create_string_buffer(_ROW_MAX)
        line = _text(_csv_row(row, _ENCODER_DECIMALS, buffer, len(buffer)), buffer)
        self._file.write(line + "\r\n")
        self._row_count += 1
        if self._row_count % 50 == 0:
            self._file.flush()

    @property
    def row_count(self) -> int:
        """Rows written in the current session."""
        return self._row_count

    def end_session(self) -> int:
        """
        Flushes and closes the active file.

        Safe to call when no session is open, and safe to call twice, so the
        window's close handler does not have to track the state itself.

        Returns:
            Number of rows written in the session that just ended.
        """
        count = self._row_count
        if self._file:
            self._file.flush()
            self._file.close()
            self._file = None
        return count
