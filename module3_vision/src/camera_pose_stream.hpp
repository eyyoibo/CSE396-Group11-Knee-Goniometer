/**
 * @file camera_pose_stream.hpp
 * @brief The real PoseStream with replaceable camera and pose detection.
 *
 * Applications use make_pose_stream() of kg_vision/pose_stream.hpp; this header
 * is for the tests.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_CAMERA_POSE_STREAM_HPP
#define KG_CAMERA_POSE_STREAM_HPP

#include <functional>
#include <memory>

#include "camera_capture.hpp"
#include "kg_vision/pose_stream.hpp"
#include "pose_tracker.hpp"

namespace kg_vision {

using DetectorFactory = std::function<std::unique_ptr<PoseDetector>()>;

std::unique_ptr<PoseStream> make_camera_pose_stream(const PoseStreamOptions &options,
                                                    const CaptureSystem &system,
                                                    DetectorFactory make_detector);

} // namespace kg_vision

#endif // KG_CAMERA_POSE_STREAM_HPP
