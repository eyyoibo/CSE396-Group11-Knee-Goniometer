/**
 * @file fake_camera.hpp
 * @brief Camera drivers and pose detectors for tests without hardware.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FAKE_CAMERA_HPP
#define KG_FAKE_CAMERA_HPP

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include <opencv2/core.hpp>

#include "camera_capture.hpp"
#include "pose_tracker.hpp"

namespace kg_test {

inline void sleep_s(double s)
{
    std::this_thread::sleep_for(std::chrono::duration<double>(s));
}

/** Every picture comes from a function: number of the read (0, 1, ..) -> picture or empty. */
class FakeDevice : public kg_vision::CaptureDevice {
public:
    using Pictures = std::function<cv::Mat(int)>;
    explicit FakeDevice(Pictures pictures, std::string name = "FAKE",
                        std::atomic<int> *released = nullptr, double property = 0.0)
        : pictures_(std::move(pictures)), name_(std::move(name)), released_(released),
          property_(property)
    {
    }
    ~FakeDevice() override
    {
        if (released_ != nullptr) {
            ++*released_;
        }
    }
    bool is_opened() const override { return true; }
    bool read(cv::Mat &frame) override
    {
        frame = pictures_(count_++);
        return !frame.empty();
    }
    double get(int) override { return property_; }
    bool set(int, double) override { return false; }
    std::string backend_name() override { return name_; }

private:
    Pictures pictures_;
    std::string name_;
    std::atomic<int> *released_;
    double property_;
    int count_ = 0;
};

/** A system with one backend that opens a FakeDevice with these pictures. */
inline kg_vision::CaptureSystem fake_system(FakeDevice::Pictures pictures,
                                            std::atomic<int> *released = nullptr,
                                            double property = 0.0)
{
    kg_vision::CaptureSystem system;
    system.backends = { 0 };
    system.open = [=](const kg_vision::CameraSource &, int) {
        return std::make_unique<FakeDevice>(pictures, "FAKE", released, property);
    };
    return system;
}

inline cv::Mat grey(int width, int height, int level)
{
    return cv::Mat(height, width, CV_8UC3, cv::Scalar::all(level));
}

/** A left leg bent by 90 degrees in a 640 x 480 picture, or nobody. */
class FakeDetector : public kg_vision::PoseDetector {
public:
    explicit FakeDetector(bool person) : person_(person) {}
    void detect(const cv::Mat &, std::int64_t, kg_pose_t &pose) override
    {
        pose = {};
        pose.found = pose.has_world = person_;
        for (auto &p : pose.image) {
            p = { 0.5, 0.5, 0.0, 0.3 };
        }
        pose.image[23] = { 0.5, 0.2, 0.0, 0.95 };
        pose.image[25] = { 0.5, 0.5, 0.0, 0.9 };
        pose.image[27] = { 0.7, 0.5, 0.0, 0.85 };
        pose.image[31] = { 0.7, 0.6, 0.0, 0.9 };
        pose.world[25] = { 0.1, 0.4, -0.2, 0.9 };
    }

private:
    bool person_;
};

} // namespace kg_test

#endif // KG_FAKE_CAMERA_HPP
