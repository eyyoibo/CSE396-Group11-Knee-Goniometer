---
title: "[M3] OpenCV 720p Video Stream and MediaPipe Pose Extraction"
labels: ["module-3", "software", "priority-high"]
milestone: "M3-Camera Pipeline"
assignees: ["Mertalp Ovali", "Cansu Bulut"]
---

## 📌 Task Description
Acquire a 720p (1280x720) @ 30 FPS sagittal video stream from a tripod-mounted camera using OpenCV. Run the pre-trained **MediaPipe Pose (BlazePose)** model locally to extract normalized 2D landmark coordinates and confidence scores for key lower-limb anatomical joints (hip, knee, ankle, foot index).

## 🎯 Acceptance Criteria
- [ ] Initialize camera stream via OpenCV `VideoCapture` confirming 1280x720 resolution at 30 FPS (the team camera is 720p). `module3_mediapipe_simulation/src/camera_capture.py::CameraCapture.start()` requests these settings, but actual resolution/FPS need confirmation. (needs a real camera)
- [ ] Convert BGR frames to RGB and feed into MediaPipe Pose (`model_complexity=1`). `module3_mediapipe_simulation/src/pose_detector.py::PoseDetector.detect_landmarks()` converts BGR to RGB and uses the MediaPipe Tasks API; it does not set `model_complexity=1`.
- [x] Extract keypoints for the camera-facing limb:
  - Left Leg: `LEFT_HIP (23)`, `LEFT_KNEE (25)`, `LEFT_ANKLE (27)`
  - Right Leg: `RIGHT_HIP (24)`, `RIGHT_KNEE (26)`, `RIGHT_ANKLE (28)`
  Indices and camera-facing leg selection are implemented in `module3_mediapipe_simulation/src/pose_detector.py`.
- [x] Extract `(x, y, visibility)` for each joint; flag frames with `visibility < 0.6` as invalid/occluded. Implemented in `module3_mediapipe_simulation/src/pose_detector.py` and `module3_mediapipe_simulation/src/live_pipeline.py`.
- [ ] Maintain an end-to-end processing throughput of at least 25 FPS on the host PC. (needs a real camera)

## 📋 Subtasks
- [ ] Implement `start()` and `read_frame()` in `module3_mediapipe_simulation/src/camera_capture.py`.
- [ ] Implement pose extraction logic in `module3_mediapipe_simulation/src/pose_detector.py`.
