/**
 * @file frame_quality.cpp
 * @brief Sharpness and brightness of one picture, see frame_quality.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "frame_quality.hpp"

#include <opencv2/imgproc.hpp>

namespace kg_vision {

FrameQuality frame_quality(const cv::Mat &bgr)
{
    constexpr int kMaxWidth = 640;
    cv::Mat grey, edges;
    cv::Scalar mean, deviation;

    cv::cvtColor(bgr, grey, cv::COLOR_BGR2GRAY);
    while (grey.cols > kMaxWidth) {
        cv::Mat half;
        cv::pyrDown(grey, half);
        grey = half;
    }
    cv::Laplacian(grey, edges, CV_16S);
    cv::meanStdDev(edges, mean, deviation);
    return { deviation[0] * deviation[0], cv::mean(grey)[0] };
}

} // namespace kg_vision
