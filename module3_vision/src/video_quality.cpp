/**
 * @file video_quality.cpp
 * @brief Frame quality of a recorded video with OpenCV, see video_quality.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "video_quality.h"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

size_t video_quality(const char *path, double *sharpness, double *brightness, size_t capacity)
{
    size_t frames = 0;
    try {
        cv::VideoCapture video(path);
        cv::Mat frame, grey, edges;
        for (; video.read(frame); frames++) {
            if (frames >= capacity) {
                continue; /* only count the rest */
            }
            cv::cvtColor(frame, grey, cv::COLOR_BGR2GRAY);
            while (grey.cols > 640) {
                cv::Mat half;
                cv::pyrDown(grey, half);
                grey = half;
            }
            cv::Scalar mean, deviation;
            cv::Laplacian(grey, edges, CV_16S);
            cv::meanStdDev(edges, mean, deviation);
            sharpness[frames] = deviation[0] * deviation[0];
            brightness[frames] = cv::mean(grey)[0];
        }
    } catch (const cv::Exception &) {
        return 0;
    }
    return frames;
}
