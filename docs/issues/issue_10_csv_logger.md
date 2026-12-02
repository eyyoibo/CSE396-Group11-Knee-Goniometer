---
title: "[M2] Synchronized Multi-Column CSV Data Logging Subsystem"
labels: ["module-2", "software", "priority-medium"]
milestone: "M2-Desktop MVP"
assignees: ["Cem Baygin", "Mertalp Ovali"]
---

## 📌 Task Description
Implement a robust multi-channel CSV logger that records synchronized timestamps, raw encoder counts, computed angles, MediaPipe landmark coordinates, and confidence scores for every session bounded by 'S' (Start) and 'P' (Pause) commands.

## 🎯 Acceptance Criteria
- [x] File naming standard: `session_YYYYMMDD_HHMMSS_<SubjectID>_<Task>.csv`. Implemented in `module2_interface_rmse/src/csv_logger.py::start_session()`.
- [ ] Required CSV header columns:
  `timestamp_ms, seq_num, enc_left_count, enc_right_count, enc_left_deg, enc_right_deg, cam_deg, cam_visibility, valid_flag`. `module2_interface_rmse/src/csv_logger.py::FIELDNAMES` instead writes `timestamp_ms, seq, left_count, right_count, left_angle, right_angle, camera_side, camera_angle, camera_ankle, visibility, valid_flag`; the names differ and the actual file includes additional camera fields.
- [ ] Buffered non-blocking disk I/O with periodic flush intervals to avoid GUI thread latency. `module2_interface_rmse/src/csv_logger.py::log_row()` flushes periodically but writes synchronously.
- [x] Automatically flush remaining buffer and close file cleanly on 'P' command or application shutdown. `module2_interface_rmse/src/csv_logger.py::end_session()` is called on recording stop and application close.

## 📋 Subtasks
- [ ] Implement `CsvLogger` class in `module2_interface_rmse/src/csv_logger.py`.
- [ ] Validate output format against reference specification in `shared/sample_session.csv`. The referenced file does not exist; no sample file has been added.
