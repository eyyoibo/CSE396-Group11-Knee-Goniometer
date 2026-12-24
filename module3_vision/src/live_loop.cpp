/**
 * @file live_loop.cpp
 * @brief The live pipeline without its window, see live_loop.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "live_loop.hpp"

#include <cmath>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include <opencv2/core/utility.hpp>

#include "frame_quality.hpp"
#include "run_log.h"
#include "tool_util.h"

namespace kg_vision {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/** Milliseconds since the last call. */
class Stopwatch {
public:
    double lap_ms()
    {
        const double now = clock_seconds();
        return (now - std::exchange(start_, now)) * 1000.0;
    }

private:
    double start_ = clock_seconds();
};

struct FileCloser {
    void operator()(std::FILE *f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

File open_for_writing(const char *path, const char *mode)
{
    File f(tool_fopen(path, mode));
    if (f == nullptr) {
        throw std::runtime_error(std::string("Could not open '") + path + "' for writing.");
    }
    return f;
}

std::vector<double> load_times(const char *path)
{
    double *times = nullptr;
    std::size_t count = 0;
    const int status = kg_load_csv_timestamps(path, &times, &count);
    if (status == -1) {
        throw MissingFile(std::string("Could not read '") + path + "'.");
    }
    if (status != 0) {
        throw std::runtime_error(std::string("'") + path
                                 + "' has no valid timestamp_s in every row.");
    }
    std::vector<double> out(times, times + count);
    std::free(times);
    return out;
}

CaptureOptions capture_options(const kg_pipeline_options_t &o)
{
    CaptureOptions c;
    if (o.video != nullptr) {
        c.source = std::string(o.video);
    } else {
        c.source = o.camera;
    }
    c.width = o.width;
    c.height = o.height;
    c.fps = o.fps;
    c.backend = o.backend;
    c.threaded = !o.no_capture_thread;
    c.rotate = o.rotate;
    kg_camera_settings_t controls;
    kg_camera_settings_default(&controls);
    controls.exposure = o.exposure;
    controls.white_balance = o.white_balance;
    controls.focus = o.focus;
    c.controls = controls;
    return c;
}

TrackerSettings tracker_settings(const kg_pipeline_options_t &o)
{
    TrackerSettings s;
    s.side = o.side;
    s.visibility = o.visibility;
    s.smoothing = kg_pipeline_smoothing(&o);
    s.landmark_smoothing = !o.no_landmark_smoothing;
    s.landmark_min_cutoff_hz = o.landmark_min_cutoff;
    s.landmark_beta = o.landmark_beta;
    return s;
}

void print_control(std::FILE *out, const char *name, const kg_camera_result_t &r)
{
    if (r.detail[0] != '\0'
        && (r.mode == KG_CAM_MODE_REJECTED || r.mode == KG_CAM_MODE_UNSUPPORTED)) {
        std::fprintf(out, "  %s: %s\n", name, r.detail);
    }
}

} // namespace

/* ------------------------------------------------------ RecordedTimestamps */

RecordedTimestamps::RecordedTimestamps(FrameSource &video, std::vector<double> times)
    : video_(video), times_(std::move(times))
{
    if (times_.size() < 2) {
        throw std::runtime_error("The timestamp CSV needs at least two frames.");
    }
}

SourceInfo RecordedTimestamps::info() const
{
    SourceInfo info = video_.info();
    const double span = times_.back() - times_.front();
    if (span > 0.0) {
        info.fps = static_cast<double>(times_.size() - 1) / span;
    }
    return info;
}

bool RecordedTimestamps::read(cv::Mat &frame, double &t)
{
    if (!video_.read(frame, t)) {
        video_ended_ = true;
        return false;
    }
    if (next_ == times_.size()) {
        extra_frames_ = true;
        return false;
    }
    t = times_[next_++];
    return true;
}

bool RecordedTimestamps::frames_matched() const
{
    return !extra_frames_ && (!video_ended_ || next_ == times_.size());
}

/* -------------------------------------------------------------------- loop */

LoopResult process_frames(const kg_pipeline_options_t &options, FrameSource &source,
                          PoseTracker &tracker, std::FILE *csv, Window *window,
                          VideoRecorder *recorder, const std::atomic<bool> &stop, std::FILE *out)
{
    LoopResult result;
    kg_rate_meter_t fps_meter{};
    std::optional<double> first_t;
    double last_person_t = 0.0;
    double last_hint_t = -std::numeric_limits<double>::infinity();

    for (;;) {
        kg_frame_timing_t timing = { kNaN, kNaN, kNaN, kNaN, kNaN, kNaN };
        cv::Mat frame;
        double t = 0.0;
        Stopwatch watch;
        const bool ok = !stop && source.read(frame, t);
        timing.capture_ms = watch.lap_ms();
        if (stop) {
            std::fputs("Stopped with Ctrl+C.\n", out);
            break;
        }
        if (!ok) {
            break;
        }
        if (!first_t.has_value()) {
            first_t = t;
        }
        t -= *first_t;
        result.duration_s = t;
        if (recorder != nullptr) {
            recorder->write(frame); /* before anything is drawn on it */
        }
        if (csv != nullptr) {
            const FrameQuality quality = frame_quality(frame);
            timing.sharpness = quality.sharpness;
            timing.brightness = quality.brightness;
        }

        watch.lap_ms();
        const bool found = tracker.detect(frame, t).found;
        timing.inference_ms = watch.lap_ms();
        const TrackedLeg tracked = tracker.measure(frame.cols, frame.rows, t);
        const kg_leg_analysis_t *leg = tracked.leg.has_value() ? &*tracked.leg : nullptr;

        ViewInput view;
        if (found) {
            last_person_t = t;
        } else if (t - last_person_t >= kNoPersonHintAfter_s) {
            view.hint = kNoPersonHint;
            if (t - last_hint_t >= 10.0) {
                std::fprintf(out,
                             "%5.1f s: no person found for %.0f s; show the body at least from "
                             "shoulders to feet.\n",
                             t, t - last_person_t);
                last_hint_t = t;
            }
        }
        timing.fps = kg_rate_meter_tick(&fps_meter, clock_seconds());

        bool keep_going = true;
        watch.lap_ms();
        if (window != nullptr) {
            view.leg = leg;
            view.knee = tracked.knee_filtered;
            view.ankle = tracked.ankle_filtered;
            view.fps = timing.fps;
            view.t = t;
            view.frame = result.frames;
            keep_going = window->show(frame, view);
        } else if (result.frames % 30 == 0) {
            char angle[32] = "-";
            if (std::isfinite(tracked.knee_filtered)) {
                std::snprintf(angle, sizeof angle, "%.3f", tracked.knee_filtered);
            }
            std::fprintf(out, "frame %ld  fps %5.1f  angle %s\n", result.frames, timing.fps,
                         angle);
        }
        timing.display_ms = watch.lap_ms();

        if (csv != nullptr) {
            kg_csv_row(csv, t, result.frames, leg, tracked.knee_filtered, tracked.ankle_filtered,
                       &timing);
        }
        result.frames++;
        if (!keep_going || (options.duration != 0.0 && t >= options.duration)) {
            break;
        }
    }
    return result;
}

/* --------------------------------------------------------------------- run */

int run_pipeline(const kg_pipeline_options_t &options, const LiveSetup &setup,
                 const std::atomic<bool> &stop, std::FILE *out, std::FILE *err)
{
    CameraCapture camera(capture_options(options), setup.capture);
    if (!camera.start()) {
        const std::string name = options.video != nullptr ? options.video
                                                          : std::to_string(options.camera);
        std::fprintf(err, "Could not open video source: %s\n", name.c_str());
        return 1;
    }
    std::optional<RecordedTimestamps> replay;
    FrameSource *source = &camera;
    if (options.timestamps != nullptr) {
        replay.emplace(camera, load_times(options.timestamps));
        source = &*replay;
    }
    const SourceInfo info = source->info();

    char started_at[40];
    kg_time_now(started_at, sizeof started_at);
    auto tracker =
        std::make_unique<PoseTracker>(setup.make_detector(), tracker_settings(options), info.fps);
    File csv;
    if (options.csv != nullptr) {
        const std::filesystem::path folder = std::filesystem::u8path(options.csv).parent_path();
        if (!folder.empty()) {
            std::filesystem::create_directories(folder);
        }
        csv = open_for_writing(options.csv, "wb");
        kg_csv_header(csv.get());
    }

    std::fprintf(out, "Source opened: %dx%d @ %.1f FPS%s%s\n", info.width, info.height, info.fps,
                 info.backend.empty() ? "" : " via ", info.backend.c_str());
    if (const kg_camera_report_t *report = camera.control_report()) {
        char summary[512];
        kg_camera_report_summary(report, summary, sizeof summary);
        std::fprintf(out, "Camera controls: %s\n", summary);
        print_control(out, "exposure", report->exposure);
        print_control(out, "white_balance", report->white_balance);
        print_control(out, "focus", report->focus);
    }
    std::fputs("Running. Stop with 'q' in the window or Ctrl+C here.\n", out);
    std::fflush(out);

    std::unique_ptr<Window> window;
    std::optional<VideoRecorder> recorder;
    LoopResult result;
    std::exception_ptr failure; /* the first one; the files are finished all the same */
    try {
        if (options.record != nullptr) {
            recorder.emplace(options.record, cv::Size(info.width, info.height), info.fps);
            recorder->start();
        }
        if (!options.no_display) {
            window = setup.make_window();
        }
        result = process_frames(options, *source, *tracker, csv.get(), window.get(),
                                recorder.has_value() ? &*recorder : nullptr, stop, out);
    } catch (...) {
        failure = std::current_exception();
    }
    std::optional<kg_camera_report_t> controls;
    if (camera.control_report() != nullptr) {
        controls = *camera.control_report();
    }
    camera.stop();
    tracker.reset();
    try {
        if (recorder.has_value()) {
            recorder->stop();
        }
    } catch (...) {
        failure = failure ? failure : std::current_exception();
    }
    std::string meta_path;
    if (csv != nullptr) {
        csv.reset();
        char model[4096];
        const kg_pose_options_t pose = { options.model, options.min_detection,
                                         options.min_tracking };
        kg_pose_model_path(&pose, model, sizeof model);
        const std::string opencv = cv::getVersionString();
        kg_run_info_t run{};
        run.options = &options;
        run.started_at = started_at;
        run.backend = info.backend.c_str();
        run.width = info.width;
        run.height = info.height;
        run.driver_fps = info.fps;
        run.controls = controls.has_value() ? &*controls : nullptr;
        run.model_path = model;
        run.frames = result.frames;
        run.duration_s = result.duration_s;
        run.frames_skipped = camera.frames_skipped();
        run.opencv_version = opencv.c_str();
        char *path = kg_metadata_path(options.csv);
        meta_path = path;
        std::free(path);
        kg_write_metadata(open_for_writing(meta_path.c_str(), "w").get(), &run);
    }
    window.reset();
    if (failure) {
        std::rethrow_exception(failure);
    }

    std::fprintf(out, "Processed %ld frames.\n", result.frames);
    if (replay.has_value() && !replay->frames_matched()) {
        std::fputs("WARNING: the video and the --timestamps CSV do not have the same number of "
                   "frames; the replay times are not reliable.\n",
                   err);
    }
    if (options.csv != nullptr) {
        std::fprintf(out, "CSV: %s  (run info: %s)\n", options.csv, meta_path.c_str());
    }
    if (options.record != nullptr) {
        std::fprintf(out, "Video: %s\n", options.record);
    }
    return 0;
}

} // namespace kg_vision
