/**
 * @file video_quality.cpp
 * @brief Frame quality of a recorded video with OpenCV, see video_quality.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "video_quality.h"

#include <opencv2/videoio.hpp>

#include "frame_quality.hpp"

size_t video_quality(const char *path, double *sharpness, double *brightness, size_t capacity)
{
    size_t frames = 0;
    try {
        cv::VideoCapture video(path);
        cv::Mat frame;
        for (; video.read(frame); frames++) {
            if (frames >= capacity) {
                continue; /* only count the rest */
            }
            const kg_vision::FrameQuality quality = kg_vision::frame_quality(frame);
            sharpness[frames] = quality.sharpness;
            brightness[frames] = quality.brightness;
        }
    } catch (const cv::Exception &) {
        return 0;
    }
    return frames;
}
