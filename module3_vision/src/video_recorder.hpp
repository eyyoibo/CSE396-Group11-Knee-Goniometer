/**
 * @file video_recorder.hpp
 * @brief Raw camera pictures to a video file, written by a thread of its own.
 *
 * Encoding costs several milliseconds and would lower the frame rate that a run
 * measures. The queue to the thread blocks when it is full instead of dropping
 * pictures: a recording with gaps could not be compared with its CSV.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_VIDEO_RECORDER_HPP
#define KG_VIDEO_RECORDER_HPP

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

namespace kg_vision {

/**
 * The file gets the nominal rate of the camera. If the loop is slower the video
 * plays too fast; the CSV of the run has the true times.
 */
class VideoRecorder {
public:
    /**
     * @param path UTF-8; the suffix selects the codec: .mp4, .avi or .mkv.
     * @param fps  0 = unknown, 30 is written.
     * @param queue_size Pictures kept before write() waits (60 = 2 s).
     */
    VideoRecorder(std::string path, cv::Size size, double fps, std::size_t queue_size = 60);
    ~VideoRecorder();
    VideoRecorder(const VideoRecorder &) = delete;
    VideoRecorder &operator=(const VideoRecorder &) = delete;

    /** @throws std::runtime_error for another suffix or a file that cannot be written. */
    void start();
    /** Queues a copy of the picture, so the caller may draw on its own one. */
    void write(const cv::Mat &frame);
    /**
     * Writes what is queued and closes the file; a second call does nothing.
     * @throws std::runtime_error if a picture did not have the size of the video.
     */
    void stop();

    long frames_written() const { return written_; }

private:
    void run();
    void finish();

    std::string path_;
    cv::Size size_;
    double fps_;
    std::size_t queue_size_;
    cv::VideoWriter writer_;
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<cv::Mat> queue_;
    bool stopping_ = false;
    std::string error_; ///< Used by the thread; read after it has ended
    long written_ = 0;
};

} // namespace kg_vision

#endif // KG_VIDEO_RECORDER_HPP
