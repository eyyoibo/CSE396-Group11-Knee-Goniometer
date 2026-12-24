/**
 * @file camera_pose_stream.cpp
 * @brief Camera to knee and ankle angles, see kg_vision/pose_stream.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "camera_pose_stream.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <utility>

#include <opencv2/imgproc.hpp>

#include "overlay.hpp"

namespace kg_vision {

namespace {

kg_side_t side_of(SideMode mode)
{
    return mode == SideMode::Left    ? KG_SIDE_LEFT
           : mode == SideMode::Right ? KG_SIDE_RIGHT
                                     : KG_SIDE_NONE;
}

kg_smoothing_t smoothing_of(const SmoothingSettings &s)
{
    return { s.cutoff_hz, static_cast<std::size_t>(std::max(1, s.median_window)),
             s.angle_min_cutoff_hz, s.angle_beta };
}

kg_camera_setting_t setting_of(const ControlSetting &s)
{
    const kg_camera_setting_kind_t kind = s.mode == ControlSetting::Mode::Auto ? KG_CAM_SETTING_AUTO
                                          : s.mode == ControlSetting::Mode::Manual
                                              ? KG_CAM_SETTING_VALUE
                                              : KG_CAM_SETTING_LOCK;
    return { kind, s.value };
}

kg_camera_settings_t controls_of(const ControlSettings &c)
{
    kg_camera_settings_t s;
    s.exposure = setting_of(c.exposure);
    s.white_balance = setting_of(c.white_balance);
    s.focus = setting_of(c.focus);
    s.settle_s = c.settle_s;
    s.step_s = c.step_s;
    s.measure_frames = c.measure_frames;
    s.verify_s = c.verify_s;
    s.min_fps_ratio = c.min_fps_ratio;
    s.brightness_tolerance = c.brightness_tolerance;
    return s;
}

Landmarks landmarks_of(const kg_landmark_t (&in)[KG_POSE_LANDMARKS])
{
    static_assert(kLandmarkCount == KG_POSE_LANDMARKS);
    Landmarks out;
    std::transform(std::begin(in), std::end(in), out.begin(), [](const kg_landmark_t &p) {
        return Landmark{ p.x, p.y, p.z, p.visibility };
    });
    return out;
}

std::string name_of(const CameraSource &source)
{
    const int *index = std::get_if<int>(&source);
    return index != nullptr ? std::to_string(*index) : std::get<std::string>(source);
}

class CameraPoseStream : public PoseStream {
public:
    CameraPoseStream(const PoseStreamOptions &options, const CaptureSystem &system,
                     DetectorFactory make_detector)
        : options_(options), system_(system), make_detector_(std::move(make_detector))
    {
    }
    ~CameraPoseStream() override { close(); }

    std::string open() override
    {
        close();
        try {
            return open_unguarded();
        } catch (const std::runtime_error &) {
            close();
            throw;
        } catch (const std::exception &e) { // cv::Exception is not a runtime_error
            close();
            throw std::runtime_error(e.what());
        }
    }

    std::optional<PoseFrame> read() override
    {
        try {
            return read_unguarded();
        } catch (const cv::Exception &e) {
            throw std::runtime_error(e.what());
        }
    }

    void set_side(SideMode side) override
    {
        options_.side = side;
        if (tracker_ != nullptr) {
            tracker_->set_side(side_of(side));
        }
    }

    void set_smoothing(const SmoothingSettings &smoothing) override
    {
        options_.smoothing = smoothing;
        if (tracker_ != nullptr) {
            tracker_->set_smoothing(smoothing_of(smoothing), smoothing.landmark_smoothing);
        }
    }

    void close() noexcept override
    {
        camera_.reset();
        tracker_.reset();
    }

private:
    std::string open_unguarded()
    {
        std::unique_ptr<PoseDetector> detector = make_detector_();
        detector->load(); // a missing model is reported before the camera is opened

        CaptureOptions capture;
        capture.source = options_.source;
        capture.width = options_.width;
        capture.height = options_.height;
        capture.fps = options_.fps;
        capture.backend = options_.backend;
        capture.controls = controls_of(options_.controls);
        capture.rotate = options_.rotate;
        camera_ = std::make_unique<CameraCapture>(capture, system_);
        if (!camera_->start()) {
            throw std::runtime_error("Could not open camera " + name_of(options_.source) + ".");
        }
        const SourceInfo info = camera_->info();

        TrackerSettings settings;
        settings.side = side_of(options_.side);
        settings.visibility = options_.visibility;
        settings.smoothing = smoothing_of(options_.smoothing);
        settings.landmark_smoothing = options_.smoothing.landmark_smoothing;
        tracker_ = std::make_unique<PoseTracker>(std::move(detector), settings, info.fps);
        fps_ = {};
        first_t_.reset();

        char text[512];
        std::snprintf(text, sizeof text, "%dx%d @ %.0f FPS", info.width, info.height,
                      info.fps > 0.0 ? info.fps : 30.0);
        std::string description = text;
        if (camera_->control_report() != nullptr) {
            kg_camera_report_summary(camera_->control_report(), text, sizeof text);
            description += std::string("; ") + text;
        }
        return description;
    }

    std::optional<PoseFrame> read_unguarded()
    {
        cv::Mat frame;
        double t = 0.0;

        if (camera_ == nullptr || tracker_ == nullptr) {
            return std::nullopt;
        }
        if (!camera_->read(frame, t)) {
            if (camera_->failed()) {
                throw std::runtime_error("camera " + name_of(options_.source)
                                         + " no longer delivers frames (unplugged or used by"
                                           " another program).");
            }
            return std::nullopt;
        }
        if (!first_t_.has_value()) {
            first_t_ = t;
        }
        const double since_start = t - *first_t_;
        const kg_pose_t &pose = tracker_->detect(frame, since_start);
        TrackedLeg tracked = tracker_->measure(frame.cols, frame.rows, since_start);

        std::optional<PoseFrame> out(std::in_place);
        PoseSample &s = out->sample;
        s.t = t;
        s.knee_filtered = tracked.knee_filtered;
        s.ankle_filtered = tracked.ankle_filtered;
        s.fps = kg_rate_meter_tick(&fps_, clock_seconds());
        s.frame_aspect = static_cast<double>(frame.cols) / frame.rows;
        if (tracked.leg.has_value()) {
            const kg_leg_analysis_t &leg = *tracked.leg;
            s.side = leg.side == KG_SIDE_LEFT ? Side::Left : Side::Right;
            s.knee = leg.angle_deg;
            s.ankle = leg.ankle_deg;
            s.valid = leg.valid;
            s.ankle_valid = leg.ankle_valid;
            s.visibility = leg.visibility;
        }
        if (pose.found) {
            s.landmarks = landmarks_of(pose.image);
            if (pose.has_world) {
                s.world_landmarks = landmarks_of(pose.world);
            }
        }
        draw_preview(frame, tracked, s.fps, out->preview);
        return out;
    }

    /** Shrinks first and draws then, which is cheaper than the other way round. */
    void draw_preview(const cv::Mat &frame, TrackedLeg &tracked, double fps,
                      PreviewImage &preview) const
    {
        const double scale = static_cast<double>(options_.preview_width) / frame.cols;
        cv::Mat small;
        preview.width = options_.preview_width;
        preview.height = std::max(1, static_cast<int>(frame.rows * scale));
        cv::resize(frame, small, { preview.width, preview.height }, 0.0, 0.0, cv::INTER_AREA);
        if (tracked.leg.has_value()) {
            kg_leg_scale(&*tracked.leg, scale);
        }
        draw_overlay(small, tracked.leg.has_value() ? &*tracked.leg : nullptr,
                     tracked.knee_filtered, tracked.ankle_filtered, fps);
        preview.rgb.resize(static_cast<std::size_t>(preview.width) * preview.height * 3);
        cv::Mat rgb(preview.height, preview.width, CV_8UC3, preview.rgb.data());
        cv::cvtColor(small, rgb, cv::COLOR_BGR2RGB);
    }

    PoseStreamOptions options_;
    CaptureSystem system_;
    DetectorFactory make_detector_;
    std::unique_ptr<CameraCapture> camera_;
    std::unique_ptr<PoseTracker> tracker_;
    kg_rate_meter_t fps_{};
    std::optional<double> first_t_;
};

} // namespace

std::unique_ptr<PoseStream> make_camera_pose_stream(const PoseStreamOptions &options,
                                                    const CaptureSystem &system,
                                                    DetectorFactory make_detector)
{
    return std::make_unique<CameraPoseStream>(options, system, std::move(make_detector));
}

std::unique_ptr<PoseStream> make_pose_stream(const PoseStreamOptions &options)
{
    return make_camera_pose_stream(options, {}, [model = options.model_path] {
        return make_mediapipe_detector(model, 0.5, 0.5);
    });
}

} // namespace kg_vision
