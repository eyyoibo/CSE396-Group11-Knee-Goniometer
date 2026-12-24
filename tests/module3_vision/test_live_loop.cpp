/**
 * @file test_live_loop.cpp
 * @brief The live pipeline and PoseStream with a fake camera and a fake pose detection.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "camera_pose_stream.hpp"
#include "fake_camera.hpp"
#include "kg_test.h"
#include "live_loop.hpp"
#include "tool_util.h"
#include "video_quality.h"

using namespace kg_vision;
using namespace kg_test;

namespace {

/** Message of the std::runtime_error thrown by @p f, "" without one. */
template <typename F>
std::string error_of(F f)
{
    try {
        f();
    } catch (const std::runtime_error &e) {
        return e.what();
    }
    return "";
}

/** @p n black pictures, 30 per second; then the end, or Ctrl+C. */
class FakeSource : public FrameSource {
public:
    explicit FakeSource(int n, std::atomic<bool> *interrupt = nullptr)
        : n_(n), interrupt_(interrupt)
    {
    }
    SourceInfo info() const override { return { 64, 48, 30.0, "FAKE" }; }
    bool read(cv::Mat &frame, double &t) override
    {
        if (i_ == n_) {
            if (interrupt_ != nullptr) {
                *interrupt_ = true;
            }
            return false;
        }
        frame = grey(64, 48, 0);
        t = ++i_ / 30.0;
        return true;
    }

private:
    int n_, i_ = 0;
    std::atomic<bool> *interrupt_;
};

class RecordingWindow : public Window {
public:
    bool show(cv::Mat &, const ViewInput &in) override
    {
        hints.push_back(in.hint);
        return true;
    }
    std::vector<std::string> hints;
};

std::string contents(std::FILE *f)
{
    std::string text;
    std::rewind(f);
    for (int c = std::fgetc(f); c != EOF; c = std::fgetc(f)) {
        text += static_cast<char>(c);
    }
    std::fclose(f);
    return text;
}

int count_of(const std::string &text, const std::string &part)
{
    int n = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
        n++;
    }
    return n;
}

kg_pipeline_options_t defaults()
{
    kg_pipeline_options_t options;
    kg_pipeline_options_default(&options);
    options.no_display = true;
    return options;
}

PoseTracker tracker(bool person)
{
    return PoseTracker(std::make_unique<FakeDetector>(person), {}, 30.0);
}

/* ---- Loop ---- */

void test_ctrl_c_keeps_the_rows()
{
    std::atomic<bool> stop{ false };
    FakeSource source(3, &stop);
    PoseTracker pose = tracker(true);
    std::FILE *csv = std::tmpfile(), *out = std::tmpfile();
    if (!CHECK(csv != nullptr && out != nullptr)) {
        return;
    }
    const LoopResult result =
        process_frames(defaults(), source, pose, csv, nullptr, nullptr, stop, out);
    CHECK(result.frames == 3);
    CHECK_NEAR(result.duration_s, 2 / 30.0, 1e-9);
    CHECK(count_of(contents(csv), "\r\n") == 3);
    CHECK(count_of(contents(out), "Stopped with Ctrl+C") == 1);
}

void test_no_person_hint()
{
    const std::atomic<bool> stop{ false };
    FakeSource source(150);
    PoseTracker pose = tracker(false);
    RecordingWindow window;
    std::FILE *out = std::tmpfile();
    if (!CHECK(out != nullptr)) {
        return;
    }
    process_frames(defaults(), source, pose, nullptr, &window, nullptr, stop, out);
    CHECK(window.hints.size() == 150);
    for (int i = 0; i < 150; i++) {
        CHECK(window.hints[i] == (i < 90 ? "" : kNoPersonHint)); // frame 90 is at 3 s
    }
    CHECK(count_of(contents(out), "no person found") == 1); // once in 10 s
}

/* ---- Replay with recorded times ---- */

void test_recorded_timestamps()
{
    const std::vector<double> times = { 0.0, 0.05, 0.095, 0.14 };
    cv::Mat frame;
    double t;

    FakeSource four(4);
    RecordedTimestamps replay(four, times);
    CHECK_NEAR(replay.info().fps, 3 / 0.14, 1e-9);
    CHECK(replay.info().width == 64 && replay.info().backend == "FAKE");
    for (const double expected : times) {
        CHECK(replay.read(frame, t) && t == expected);
        CHECK(replay.frames_matched()); // stopping early is not a mismatch
    }
    CHECK(!replay.read(frame, t) && replay.frames_matched());

    for (const int pictures : { 5, 3 }) { // more, fewer than times
        FakeSource source(pictures);
        RecordedTimestamps other(source, times);
        while (other.read(frame, t)) {
        }
        CHECK(!other.frames_matched());
    }
    FakeSource one(1);
    CHECK(!error_of([&] { RecordedTimestamps(one, { 0.0 }); }).empty());
}

/* ---- Recording ---- */

void test_recorder(const std::filesystem::path &folder)
{
    /* Also a folder that does not exist yet, with letters outside ASCII. */
    const std::string path =
        (folder / std::filesystem::u8path("kay\xc4\xb1t") / "clip.avi").u8string();
    VideoRecorder recorder(path, { 64, 48 }, 30.0, 2);
    CHECK(!error_of([&] { recorder.write(grey(64, 48, 0)); }).empty()); // not started
    recorder.start();
    for (int i = 0; i < 12; i++) {
        cv::Mat frame = grey(64, 48, 10 * i);
        recorder.write(frame);
        frame.setTo(255); // drawing on it must not reach the file
    }
    recorder.stop();
    recorder.stop();
    CHECK(recorder.frames_written() == 12);

    cv::VideoCapture video(path);
    cv::Mat frame;
    int n = 0;
    for (; video.read(frame); n++) {
        if (n == 3) {
            CHECK_NEAR(cv::mean(frame)[0], 30.0, 6.0);
        }
    }
    CHECK(n == 12);

    /* analyze_camera_run measures old recordings this way. */
    double sharpness[8] = { 0.0 }, brightness[8] = { 0.0 };
    CHECK(video_quality(path.c_str(), sharpness, brightness, 8) == 12);
    CHECK_NEAR(brightness[3], 30.0, 6.0);
    CHECK(brightness[7] > brightness[3] && sharpness[7] < 1.0);
    CHECK(video_quality("does_not_exist.avi", sharpness, brightness, 8) == 0);

    VideoRecorder wrong((folder / "wrong.avi").u8string(), { 64, 48 }, 30.0);
    wrong.start();
    wrong.write(grey(10, 10, 0));
    CHECK(error_of([&] { wrong.stop(); }).find("does not match") != std::string::npos);
    VideoRecorder gif((folder / "clip.gif").u8string(), { 64, 48 }, 30.0);
    CHECK(error_of([&] { gif.start(); }).find("Unsupported") != std::string::npos);
}

/* ---- Whole run ---- */

std::string file_text(const std::filesystem::path &path)
{
    std::ifstream f(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(f), {} };
}

void test_whole_run(const std::filesystem::path &folder)
{
    const std::atomic<bool> stop{ false };
    const std::string csv = (folder / "new" / "run.csv").u8string();
    const std::string video = (folder / "new" / "run.avi").u8string();
    kg_pipeline_options_t options = defaults();
    options.csv = csv.c_str();
    options.record = video.c_str();
    options.no_capture_thread = true;
    options.duration = 0.2;
    options.exposure.kind = options.white_balance.kind = options.focus.kind = KG_CAM_SETTING_AUTO;

    LiveSetup setup;
    setup.capture = fake_system([](int i) {
        sleep_s(0.01);
        return grey(64, 48, 100 + i % 10);
    }, nullptr, 0.0);
    setup.make_detector = [] { return std::make_unique<FakeDetector>(true); };
    std::FILE *out = std::tmpfile(), *err = std::tmpfile();
    if (!CHECK(out != nullptr && err != nullptr)) {
        return;
    }
    options.width = 64; // the fake driver reports no size
    options.height = 48;
    CHECK(run_pipeline(options, setup, stop, out, err) == 0);
    const std::string messages = contents(out);
    CHECK(contents(err).empty());
    CHECK(messages.find("Source opened: 64x48 @ 30.0 FPS via FAKE") == 0);
    CHECK(messages.find("Camera controls: exposure auto") != std::string::npos);

    csv_table table;
    if (CHECK(csv_load(csv.c_str(), &table) == 0)) {
        CHECK(table.rows >= 3);
        CHECK(messages.find("Processed " + std::to_string(table.rows) + " frames.")
              != std::string::npos);
        for (std::size_t i = 0; i < table.rows; i++) {
            const auto cell = [&](const char *name) {
                return std::string(csv_cell(&table, i, csv_column(&table, name)));
            };
            CHECK(cell("side") == "left" && cell("valid") == "1");
            CHECK(cell("knee_visibility") == "0.900");
            CHECK(cell("angle_raw_deg") == "90.000");
            CHECK(std::atof(cell("sharpness").c_str()) == 0.0);
            CHECK(!cell("capture_ms").empty() && !cell("inference_ms").empty());
        }
        cv::VideoCapture recorded(video);
        cv::Mat frame;
        std::size_t n = 0;
        while (recorded.read(frame)) {
            n++;
        }
        CHECK(n == table.rows);
        csv_free(&table);
    }
    const std::string meta = file_text(folder / "new" / "run.meta.json");
    CHECK(meta.find("\"backend\": \"FAKE\"") != std::string::npos);
    CHECK(meta.find("\"model\": \"pose_landmarker_full.task\"") != std::string::npos);
}

void test_failures_of_a_run(const std::filesystem::path &folder)
{
    const std::atomic<bool> stop{ false };
    kg_pipeline_options_t options = defaults();
    LiveSetup setup;
    std::FILE *out = std::tmpfile(), *err = std::tmpfile();
    if (!CHECK(out != nullptr && err != nullptr)) {
        return;
    }
    setup.capture.backends = {};
    CHECK(run_pipeline(options, setup, stop, out, err) == 1);
    CHECK(contents(err).find("Could not open video source: 0") == 0);
    err = std::tmpfile();

    /* No model: reported, and the files of the run are complete. */
    const std::string csv = (folder / "failed.csv").u8string();
    options.csv = csv.c_str();
    options.model = "does_not_exist.task";
    options.exposure.kind = options.white_balance.kind = options.focus.kind = KG_CAM_SETTING_AUTO;
    setup.capture = fake_system([](int) { return grey(64, 48, 100); });
    setup.make_detector = [&] { return make_mediapipe_detector(options.model, 0.5, 0.5); };
    bool missing = false;
    try {
        run_pipeline(options, setup, stop, out, err);
    } catch (const MissingFile &e) {
        missing = std::strstr(e.what(), "does_not_exist.task") != nullptr;
    }
    CHECK(missing);
    CHECK(file_text(folder / "failed.meta.json").find("\"frames\": 0") != std::string::npos);
    std::fclose(out);
    std::fclose(err);
}

/* ---- PoseStream ---- */

PoseStreamOptions stream_options()
{
    PoseStreamOptions options;
    options.source = 0;
    options.controls.exposure = options.controls.white_balance = options.controls.focus =
        ControlSetting::automatic();
    return options;
}

std::unique_ptr<PoseStream> stream(FakeDevice::Pictures pictures, bool person,
                                   const PoseStreamOptions &options = stream_options())
{
    return make_camera_pose_stream(options, fake_system(std::move(pictures)),
                                   [=] { return std::make_unique<FakeDetector>(person); });
}

void test_stream_sample_and_preview()
{
    auto s = stream([](int) {
        sleep_s(0.002);
        return grey(640, 480, 60);
    }, true);
    CHECK(!s->read().has_value()); // not open yet
    CHECK(s->open().find("640x480 @ 30 FPS; exposure auto") == 0);
    const double before = clock_seconds();
    auto frame = s->read();
    frame = s->read();
    if (!CHECK(frame.has_value())) {
        return;
    }
    const PoseSample &sample = frame->sample;
    CHECK(std::fabs(sample.t - before) < 5.0); // on the clock of the contract
    CHECK(sample.side == Side::Left && sample.valid && sample.ankle_valid);
    CHECK_NEAR(sample.knee, 90.0, 1e-9);
    CHECK_NEAR(sample.knee_filtered, 90.0, 1e-9);
    CHECK_NEAR(sample.visibility, 0.85, 1e-12);
    CHECK_NEAR(sample.frame_aspect, 640.0 / 480.0, 1e-12);
    CHECK(sample.landmarks.has_value() && (*sample.landmarks)[27].x == 0.7);
    CHECK(sample.world_landmarks.has_value() && (*sample.world_landmarks)[25].z == -0.2);
    CHECK(frame->preview.width == 480 && frame->preview.height == 360);
    CHECK(frame->preview.rgb.size() == 480u * 360u * 3u);
    s->set_side(SideMode::Right); // hidden in the fake pose
    frame = s->read();
    CHECK(frame.has_value() && frame->sample.side == Side::Right && !frame->sample.valid);
    SmoothingSettings smoothing;
    smoothing.median_window = 5;
    smoothing.landmark_smoothing = false;
    s->set_smoothing(smoothing);
    CHECK(s->read().has_value());
    s->close();
    s->close();
    CHECK(!s->read().has_value());
}

void test_nobody_in_the_picture()
{
    auto s = stream([](int) { return grey(64, 48, 0); }, false);
    s->open();
    const auto frame = s->read();
    CHECK(frame.has_value() && frame->sample.side == Side::None);
    CHECK(frame.has_value() && std::isnan(frame->sample.knee) && !frame->sample.valid);
    CHECK(frame.has_value() && !frame->sample.landmarks.has_value()
          && !frame->sample.world_landmarks.has_value());
}

void test_unplugged_camera_is_reported()
{
    auto s = stream([](int i) {
        sleep_s(0.001);
        return i < 4 ? grey(64, 48, 0) : cv::Mat();
    }, false);
    s->open();
    const std::string error = error_of([&] {
        for (int i = 0; i < 20; i++) {
            s->read();
        }
    });
    CHECK(error.find("camera 0 no longer delivers frames") == 0);
    s->close();
    CHECK(!s->read().has_value()); // closed, not failed
}

void test_short_dropout_is_survived()
{
    auto s = stream([](int i) {
        sleep_s(0.001);
        return i >= 4 && i < 24 ? cv::Mat() : grey(64, 48, 0);
    }, false);
    s->open();
    int frames = 0;
    for (int i = 0; i < 20; i++) {
        frames += s->read().has_value();
    }
    CHECK(frames == 20);
}

void test_end_of_a_video_is_not_an_error()
{
    PoseStreamOptions options = stream_options();
    options.source = std::string("run.mp4");
    auto s = stream([](int i) { return i < 3 ? grey(64, 48, 0) : cv::Mat(); }, false, options);
    CHECK(s->open() == "640x480 @ 30 FPS"); // no controls for a file
    for (int i = 0; i < 3; i++) {
        CHECK(s->read().has_value());
    }
    CHECK(!s->read().has_value() && !s->read().has_value());
}

void test_errors_of_open()
{
    CaptureSystem nothing;
    nothing.backends = {};
    auto s = make_camera_pose_stream(stream_options(), nothing,
                                     [] { return std::make_unique<FakeDetector>(true); });
    CHECK(error_of([&] { s->open(); }) == "Could not open camera 0.");

    PoseStreamOptions options = stream_options();
    options.model_path = "does_not_exist.task";
    s = make_pose_stream(options); // the model is checked before the camera is opened
    CHECK(error_of([&] { s->open(); }).find("does_not_exist.task") != std::string::npos);

    options = stream_options();
    options.rotate = 45;
    s = stream([](int) { return grey(64, 48, 0); }, true, options);
    CHECK(!error_of([&] { s->open(); }).empty());
}

} // namespace

int main()
{
    const std::filesystem::path folder = "kg_test_live_loop";
    std::filesystem::create_directories(folder);

    test_ctrl_c_keeps_the_rows();
    test_no_person_hint();
    test_recorded_timestamps();
    test_recorder(folder);
    test_whole_run(folder);
    test_failures_of_a_run(folder);
    test_stream_sample_and_preview();
    test_nobody_in_the_picture();
    test_unplugged_camera_is_reported();
    test_short_dropout_is_survived();
    test_end_of_a_video_is_not_an_error();
    test_errors_of_open();
    std::filesystem::remove_all(folder);
    return kg_test_result("live_loop");
}
