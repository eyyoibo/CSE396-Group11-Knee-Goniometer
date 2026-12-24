"""
CSV Data Logger Module — Synchronized Session Disk Exporter

Handles timestamped CSV session creation, buffered row writing,
and safe file closure for synchronized dual-modal kinematics records.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import csv
import re
from datetime import datetime
from pathlib import Path
from typing import Optional, Dict, Any


def file_label(text: str) -> str:
    """``text`` with "-" for the characters Windows does not allow in a file name."""
    return re.sub(r'[<>:"/\\|?*\x00-\x1f]', "-", text)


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
        self._file = None
        self._writer: Optional[csv.DictWriter] = None
        self._row_count = 0

    def start_session(self, subject_id: str = "SUBJ_01", task_name: str = "SQUAT") -> Path:
        """
        Opens a new recording file and writes its header row.

        The name follows the issue_10 convention
        ``session_YYYYMMDD_HHMMSS_<subject_id>_<task_name>.csv``, so a
        session is identifiable from the file name alone. Characters a file
        name cannot have become "-" (``file_label``). ``newline=""`` is
        required by the csv module on Windows, otherwise every row would be
        followed by a blank line.

        Args:
            subject_id: Participant code, e.g. ``SUBJ_01``.
            task_name: Movement task, e.g. ``SQUAT`` or ``BENCH``.

        Returns:
            Path of the file that was opened.
        """
        timestamp_str = datetime.now().strftime("%Y%m%d_%H%M%S")
        filename = f"session_{timestamp_str}_{file_label(subject_id)}_{file_label(task_name)}.csv"
        file_path = self.output_dir / filename

        self._file = open(file_path, mode="w", newline="", encoding="utf-8")
        self._writer = csv.DictWriter(self._file, fieldnames=self.FIELDNAMES)
        self._writer.writeheader()
        self._row_count = 0
        return file_path

    def log_row(self, row_data: Dict[str, Any]) -> None:
        """
        Appends one synchronized row to the active session.

        Missing keys are written as empty cells, and keys that are not in
        FIELDNAMES are dropped, so a caller cannot change the column layout
        halfway through a file. The buffer is flushed every 50 rows (about
        once a second at 50 Hz): often enough that a crash loses almost
        nothing, rare enough not to stall the GUI thread on disk I/O.

        Args:
            row_data: Values keyed by column name; see FIELDNAMES.
        """
        if self._writer:
            filtered_data = {k: row_data.get(k, "") for k in self.FIELDNAMES}
            self._writer.writerow(filtered_data)
            self._row_count += 1
            if self._row_count % 50 == 0 and self._file:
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
            self._writer = None
        return count
