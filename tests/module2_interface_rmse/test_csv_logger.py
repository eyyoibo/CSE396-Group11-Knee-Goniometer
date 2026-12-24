"""
Session recorder: file name, columns and row text of module2_interface_rmse.src.csv_logger.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import re

import pytest

from module2_interface_rmse.src.csv_logger import CSVLogger

ENCODER_ROW = {"timestamp_ms": 1000, "seq": 7, "left_count": -12, "right_count": 34,
               "left_angle": "12.5000", "right_angle": "-0.0180", "valid_flag": 0}


def test_rows_with_and_without_camera(tmp_path):
    logger = CSVLogger(str(tmp_path))
    path = logger.start_session("SUBJ_01", "SQUAT")
    logger.log_row(ENCODER_ROW)
    logger.log_row({**ENCODER_ROW, "camera_side": "left", "camera_angle": "13.250",
                    "camera_ankle": "", "visibility": "0.981", "valid_flag": 1})
    assert logger.row_count == 2
    assert logger.end_session() == 2
    assert path.read_bytes().decode("utf-8") == (
        "timestamp_ms,seq,left_count,right_count,left_angle,right_angle,"
        "camera_side,camera_angle,camera_ankle,visibility,valid_flag\r\n"
        "1000,7,-12,34,12.5000,-0.0180,,,,,0\r\n"
        "1000,7,-12,34,12.5000,-0.0180,left,13.250,,0.981,1\r\n")


def test_file_name_has_time_subject_and_task(tmp_path):
    logger = CSVLogger(str(tmp_path))
    path = logger.start_session("SUBJ_01", "SQUAT")
    logger.end_session()
    assert re.fullmatch(r"session_\d{8}_\d{6}_SUBJ_01_SQUAT\.csv", path.name)


@pytest.mark.parametrize("typed,stored", [
    ("A/B", "A-B"), ("A\\B", "A-B"), ("C:1", "C-1"), ("what?*", "what--"),
    ("<a>|\"b\"", "-a---b-"), ("tab\there", "tab-here"), ("Çağrı 2", "Çağrı 2"),
])
def test_characters_a_file_name_cannot_have_are_replaced(tmp_path, typed, stored):
    logger = CSVLogger(str(tmp_path))
    path = logger.start_session(typed, "SQUAT")
    logger.log_row(ENCODER_ROW)
    logger.end_session()
    assert path.name.endswith(f"_{stored}_SQUAT.csv")
    assert [p.name for p in tmp_path.iterdir()] == [path.name]
    assert path.stat().st_size > 0
