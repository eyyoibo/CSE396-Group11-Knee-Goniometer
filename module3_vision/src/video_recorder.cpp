/**
 * @file video_recorder.cpp
 * @brief Raw camera pictures to a video file, see video_recorder.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "video_recorder.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace kg_vision {

VideoRecorder::VideoRecorder(std::string path, cv::Size size, double fps, std::size_t queue_size)
    : path_(std::move(path)), size_(size), fps_(fps > 0.0 ? fps : 30.0),
      queue_size_(std::max<std::size_t>(1, queue_size))
{
}

VideoRecorder::~VideoRecorder()
{
    finish();
}

void VideoRecorder::start()
{
    const std::filesystem::path path = std::filesystem::u8path(path_);
    std::string suffix = path.extension().u8string();
    std::transform(suffix.begin(), suffix.end(), suffix.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    int codec;
    if (suffix == ".mp4") {
        codec = cv::VideoWriter::fourcc('m', 'p', '4', 'v'); // plays without extra codecs
    } else if (suffix == ".avi" || suffix == ".mkv") {
        codec = cv::VideoWriter::fourcc('M', 'J', 'P', 'G'); // larger, cheaper to encode
    } else {
        throw std::runtime_error("Unsupported video suffix '" + suffix
                                 + "'; use one of .avi, .mkv, .mp4.");
    }
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path());
    }
    if (!writer_.open(path_, codec, fps_, size_)) {
        throw std::runtime_error("Could not open '" + path_ + "' for writing.");
    }
    thread_ = std::thread(&VideoRecorder::run, this);
}

void VideoRecorder::write(const cv::Mat &frame)
{
    if (!thread_.joinable()) {
        throw std::runtime_error("The recording was not started.");
    }
    cv::Mat copy = frame.clone();
    std::unique_lock<std::mutex> lock(mutex_);
    changed_.wait(lock, [&] { return queue_.size() < queue_size_; });
    queue_.push_back(std::move(copy));
    changed_.notify_all();
}

void VideoRecorder::finish()
{
    if (!thread_.joinable()) {
        return;
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_all();
    thread_.join();
    writer_.release();
}

void VideoRecorder::stop()
{
    finish();
    if (!error_.empty()) {
        throw std::runtime_error(std::exchange(error_, ""));
    }
}

void VideoRecorder::run()
{
    for (;;) {
        cv::Mat frame;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            changed_.wait(lock, [&] { return !queue_.empty() || stopping_; });
            if (queue_.empty()) {
                return;
            }
            frame = std::move(queue_.front());
            queue_.pop_front();
        }
        changed_.notify_all();
        if (!error_.empty()) {
            continue; // keep emptying the queue, so write() never waits forever
        }
        if (frame.size() != size_) {
            error_ = "Frame size " + std::to_string(frame.cols) + "x" + std::to_string(frame.rows)
                     + " does not match the recording size " + std::to_string(size_.width) + "x"
                     + std::to_string(size_.height) + ".";
            continue;
        }
        try {
            writer_.write(frame);
            written_++;
        } catch (const cv::Exception &e) {
            error_ = e.what();
        }
    }
}

} // namespace kg_vision
