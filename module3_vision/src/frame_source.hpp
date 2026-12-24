/**
 * @file frame_source.hpp
 * @brief Where the pipeline gets its pictures from.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FRAME_SOURCE_HPP
#define KG_FRAME_SOURCE_HPP

#include <string>

#include <opencv2/core.hpp>

namespace kg_vision {

struct SourceInfo {
    int width = 0;
    int height = 0;
    double fps = 0.0;    ///< Nominal rate; 0 = unknown
    std::string backend; ///< OpenCV backend, e.g. "DSHOW" or "FFMPEG"
};

class FrameSource {
public:
    virtual ~FrameSource() = default;
    virtual SourceInfo info() const = 0;
    /**
     * Next BGR picture and its time in seconds.
     * @return false at the end of the source or if no picture came.
     */
    virtual bool read(cv::Mat &frame, double &t) = 0;
};

} // namespace kg_vision

#endif // KG_FRAME_SOURCE_HPP
