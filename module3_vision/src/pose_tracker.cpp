/**
 * @file pose_tracker.cpp
 * @brief One picture to knee and ankle angle, see pose_tracker.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "pose_tracker.hpp"

#include <array>
#include <cmath>
#include <limits>

#include <opencv2/imgproc.hpp>

namespace kg_vision {

namespace {

void require(kg_status_t status, const char *message)
{
    if (status != KG_OK) {
        throw std::runtime_error(message);
    }
}

class MediaPipeDetector : public PoseDetector {
public:
    MediaPipeDetector(const std::string &model_path, double min_detection, double min_tracking)
        : model_path_(model_path), min_detection_(min_detection), min_tracking_(min_tracking)
    {
    }
    ~MediaPipeDetector() override { kg_pose_landmarker_destroy(landmarker_); }
    MediaPipeDetector(const MediaPipeDetector &) = delete;
    MediaPipeDetector &operator=(const MediaPipeDetector &) = delete;

    void load() override
    {
        if (landmarker_ == nullptr) {
            const kg_pose_options_t options{ model_path_.c_str(), min_detection_, min_tracking_ };
            check(kg_pose_landmarker_create(&options, &landmarker_, error_));
        }
    }

    void detect(const cv::Mat &bgr, std::int64_t timestamp_ms, kg_pose_t &pose) override
    {
        load();
        cv::cvtColor(bgr, rgb_, cv::COLOR_BGR2RGB); /* always without padding */
        check(kg_pose_landmarker_detect(landmarker_, rgb_.data, rgb_.cols, rgb_.rows, timestamp_ms,
                                        &pose, error_));
    }

private:
    void check(kg_pose_status_t status) const
    {
        if (status == KG_POSE_NO_MODEL || status == KG_POSE_NO_LIBRARY) {
            throw MissingFile(error_);
        }
        if (status != KG_POSE_OK) {
            throw std::runtime_error(error_);
        }
    }

    std::string model_path_;
    double min_detection_, min_tracking_;
    kg_pose_landmarker_t *landmarker_ = nullptr;
    cv::Mat rgb_;
    char error_[KG_POSE_ERROR_SIZE] = "";
};

} // namespace

std::unique_ptr<PoseDetector> make_mediapipe_detector(const std::string &model_path,
                                                      double min_detection, double min_tracking)
{
    return std::make_unique<MediaPipeDetector>(model_path, min_detection, min_tracking);
}

PoseTracker::PoseTracker(std::unique_ptr<PoseDetector> detector, const TrackerSettings &settings,
                         double fps)
    : detector_(std::move(detector)), settings_(settings), fps_(fps > 0.0 ? fps : 30.0)
{
    require(kg_leg_tracker_init(&leg_tracker_, settings.visibility),
            "The visibility threshold must be between 0 and 1.");
    require(kg_landmark_smoother_init(&landmark_smoother_, settings.landmark_min_cutoff_hz,
                                      settings.landmark_beta, KG_LANDMARK_D_CUTOFF_HZ,
                                      KG_LANDMARK_RESET_GAP_S),
            "The landmark filter needs a cutoff above 0 and a beta of at least 0.");
    make_filters();
}

void PoseTracker::make_filters()
{
    const double fps = kg_rate_meter_ready(&rate_) ? kg_rate_meter_rate(&rate_) : fps_;
    for (DisplayFilter *filter : { &knee_, &ankle_ }) {
        filter->median_buffer.assign(2 * settings_.smoothing.median_window, 0.0);
        require(kg_display_smoother_init(&filter->smoother, &settings_.smoothing, fps,
                                         filter->median_buffer.data()),
                "The smoothing settings cannot be used.");
    }
}

void PoseTracker::set_smoothing(const kg_smoothing_t &smoothing, bool landmark_smoothing)
{
    if (landmark_smoothing != settings_.landmark_smoothing) {
        kg_landmark_smoother_reset(&landmark_smoother_);
    }
    settings_.landmark_smoothing = landmark_smoothing;
    settings_.smoothing = smoothing;
    make_filters();
}

const kg_pose_t &PoseTracker::detect(const cv::Mat &bgr, double t)
{
    /* rounds halves to even, as the Python version */
    detector_->detect(bgr, static_cast<std::int64_t>(std::nearbyint(t * 1000.0)), pose_);
    return pose_;
}

TrackedLeg PoseTracker::measure(int width, int height, double t)
{
    TrackedLeg result;
    kg_leg_analysis_t leg;
    std::array<kg_landmark_t, KG_POSE_LANDMARKS> smoothed;
    const bool smooth = pose_.found && settings_.landmark_smoothing;

    if (smooth) {
        require(kg_landmark_smoother_update(&landmark_smoother_, pose_.image, KG_POSE_LANDMARKS,
                                            t, smoothed.data()),
                "The landmark filter failed.");
    }
    const bool found = kg_leg_analyze(&leg_tracker_, pose_.found ? pose_.image : nullptr,
                                      smooth ? smoothed.data() : nullptr, width, height,
                                      settings_.side, &leg);
    const double rate = kg_rate_meter_tick(&rate_, t);
    if (kg_rate_meter_ready(&rate_)) {
        kg_display_smoother_set_rate(&knee_.smoother, rate);
        kg_display_smoother_set_rate(&ankle_.smoother, rate);
    }
    result.knee_filtered = kg_display_smoother_update(&knee_.smoother, leg.angle_smoothed_deg, t);
    result.ankle_filtered =
        kg_display_smoother_update(&ankle_.smoother, leg.ankle_smoothed_deg, t);
    if (found) {
        result.leg = leg;
    }
    return result;
}

} // namespace kg_vision
