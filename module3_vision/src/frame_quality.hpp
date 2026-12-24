/**
 * @file frame_quality.hpp
 * @brief Sharpness and brightness of one picture, to see focus hunting and
 * exposure changes over a run.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FRAME_QUALITY_HPP
#define KG_FRAME_QUALITY_HPP

#include <opencv2/core.hpp>

namespace kg_vision {

struct FrameQuality {
    double sharpness = 0.0;  ///< Variance of the Laplacian of the grey picture
    double brightness = 0.0; ///< Mean grey level, 0 .. 255
};

/**
 * Sharpness depends on the scene: compare it only within a run or between runs
 * of the same scene. Pictures wider than 640 are halved first, so compare runs
 * of the same resolution.
 */
FrameQuality frame_quality(const cv::Mat &bgr);

} // namespace kg_vision

#endif // KG_FRAME_QUALITY_HPP
