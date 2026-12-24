/**
 * @file test_camera_capture.cpp
 * @brief Opening, reading and probing of cameras with fake drivers.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <algorithm>
#include <stdexcept>

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include "fake_camera.hpp"
#include "frame_quality.hpp"
#include "kg_test.h"

using namespace kg_vision;
using namespace kg_test;

namespace {

/* ---- Background reader ---- */

CaptureOptions threaded()
{
    CaptureOptions options;
    options.width = options.height = 4;
    return options;
}

/** Pictures with the number of the read as their grey level. */
FakeDevice::Pictures numbered(double period_s, int count = 1 << 30)
{
    return [=](int i) {
        sleep_s(period_s);
        return i < count ? grey(4, 4, i % 256) : cv::Mat();
    };
}

void test_slow_loop_gets_the_newest_frame()
{
    CameraCapture camera(threaded(), fake_system(numbered(0.005)));
    cv::Mat first, second;
    double t1 = 0.0, t2 = 0.0;
    if (!CHECK(camera.start()) || !CHECK(camera.read(first, t1))) {
        return;
    }
    sleep_s(0.1); // the loop is busy for several pictures
    CHECK(camera.read(second, t2) && t2 > t1);
    CHECK(second.data[0] - first.data[0] >= 4); // the newest, not the next one
    CHECK(camera.frames_skipped() >= 3);
    camera.stop();
    CHECK(camera.frames_skipped() >= 3); // still there for the run info
    CHECK(!camera.read(second, t2));
}

void test_each_frame_is_returned_once()
{
    CameraCapture camera(threaded(), fake_system(numbered(0.002)));
    int last = -1;
    CHECK(camera.start());
    for (int i = 0; i < 20; i++) {
        cv::Mat frame;
        double t;
        CHECK(camera.read(frame, t));
        CHECK(frame.data[0] > last);
        last = frame.data[0];
    }
}

void test_dead_camera_ends_the_stream()
{
    std::atomic<int> released{ 0 };
    CameraCapture camera(threaded(), fake_system(numbered(0.0, 4), &released));
    cv::Mat frame;
    double t;
    bool ok = camera.start();
    CHECK(ok);
    for (int i = 0; i < 5; i++) {
        ok = camera.read(frame, t);
    }
    CHECK(!ok && camera.failed());
    camera.stop();
    CHECK(released == 1);
}

/* ---- Rotation ---- */

cv::Mat marked(int)
{
    cv::Mat frame = grey(6, 4, 0);
    frame.at<cv::Vec3b>(0, 0) = { 255, 255, 255 };
    return frame;
}

void test_rotation()
{
    for (const bool in_thread : { false, true }) {
        CaptureOptions options;
        options.threaded = in_thread;
        options.rotate = 180;
        CameraCapture camera(options, fake_system(marked));
        cv::Mat frame;
        double t;
        CHECK(camera.start() && camera.read(frame, t));
        CHECK(frame.size() == cv::Size(6, 4));
        CHECK(frame.at<cv::Vec3b>(3, 5)[0] == 255 && frame.at<cv::Vec3b>(0, 0)[0] == 0);
    }
    CaptureOptions options;
    options.rotate = 90;
    CameraCapture camera(options, fake_system(marked, nullptr, 30.0));
    cv::Mat frame;
    double t;
    CHECK(camera.start() && camera.read(frame, t));
    CHECK(frame.size() == cv::Size(4, 6));
    CHECK(frame.at<cv::Vec3b>(0, 3)[0] == 255); // top left went to top right
}

void test_bad_options()
{
    CaptureOptions rotate, backend;
    rotate.rotate = 45;
    backend.backend = "v4l";
    for (const CaptureOptions &options : { rotate, backend }) {
        bool refused = false;
        try {
            CameraCapture camera(options);
        } catch (const std::runtime_error &) {
            refused = true;
        }
        CHECK(refused);
    }
}

/* ---- Backends ---- */

void test_backends_of_the_system()
{
#ifdef _WIN32
    CHECK((default_backends() == std::vector<int>{ cv::CAP_MSMF, cv::CAP_DSHOW }));
#else
    CHECK((default_backends() == std::vector<int>{ cv::CAP_ANY }));
#endif
}

void test_hanging_open_falls_back_to_the_next_backend()
{
    std::atomic<int> released{ 0 };
    CaptureSystem system;
    system.backends = { 1, 2 };
    system.open_timeout_s = 0.05;
    system.open = [&](const CameraSource &, int api) {
        if (api == 1) {
            sleep_s(0.3); // the "hanging" driver
        }
        return std::make_unique<FakeDevice>([](int) { return grey(64, 48, 120); },
                                            api == 1 ? "A" : "B", api == 1 ? &released : nullptr,
                                            30.0);
    };
    const auto probe = probe_camera(0, system);
    if (CHECK(probe.has_value())) {
        CHECK(probe->width == 64 && probe->height == 48 && probe->fps == 30.0);
        CHECK(probe->backend == "B" && probe->brightness == 120.0);
    }
    for (int i = 0; i < 100 && released == 0; i++) {
        sleep_s(0.02);
    }
    CHECK(released == 1); // the late camera was not kept
}

void test_only_the_requested_backend_is_tried()
{
    std::vector<int> tried;
    CaptureSystem system;
    system.open = [&](const CameraSource &, int api) {
        tried.push_back(api);
        return std::unique_ptr<CaptureDevice>();
    };
    CaptureOptions options;
    options.backend = "dshow";
    CHECK(!CameraCapture(options, system).start());
    CHECK((tried == std::vector<int>{ cv::CAP_DSHOW }));
}

/* ---- List of cameras ---- */

void test_labels()
{
    CHECK(camera_label(1, { 1280, 720, 30.0, "DSHOW", 5.0 })
          == "Camera 1 - 1280x720 @ 30 FPS (DSHOW) - dark image: lens covered?");
    CHECK(camera_label(0, { 640, 480, 0.0, "", 100.0 }) == "Camera 0 - 640x480");
}

void test_black_first_frames_are_not_dark()
{
    const auto probe = probe_camera(0, fake_system([](int i) {
        const int levels[] = { 0, 0, 2, 5, 40, 90 };
        return grey(8, 8, levels[std::min(i, 5)]);
    }));
    CHECK(probe.has_value() && probe->brightness >= kDarkImageLevel);
}

void test_covered_lens_is_dark()
{
    CaptureSystem system = fake_system([](int) { return grey(8, 8, 3); });
    system.dark_probe_s = 0.05;
    const auto probe = probe_camera(0, system);
    CHECK(probe.has_value() && probe->brightness < kDarkImageLevel);
}

void test_camera_without_pictures_is_not_listed()
{
    CHECK(!probe_camera(0, fake_system([](int) { return cv::Mat(); })).has_value());
}

/* ---- Picture quality ---- */

void test_quality_sees_blur_and_brightness()
{
    cv::Mat noise(480, 640, CV_8UC1), sharp, blurred, large;
    cv::theRNG().state = 1;
    cv::randu(noise, 0, 256);
    cv::cvtColor(noise > 127, sharp, cv::COLOR_GRAY2BGR);
    cv::GaussianBlur(sharp, blurred, { 15, 15 }, 5);
    cv::resize(sharp, large, { 1280, 960 }, 0, 0, cv::INTER_NEAREST);
    const FrameQuality quality = frame_quality(sharp);
    CHECK(frame_quality(blurred).sharpness < 0.1 * quality.sharpness);
    CHECK_NEAR(quality.brightness, 127.5, 2.0);
    CHECK_NEAR(frame_quality(large).brightness, quality.brightness, 2.0);
}

} // namespace

int main()
{
    test_slow_loop_gets_the_newest_frame();
    test_each_frame_is_returned_once();
    test_dead_camera_ends_the_stream();
    test_rotation();
    test_bad_options();
    test_backends_of_the_system();
    test_hanging_open_falls_back_to_the_next_backend();
    test_only_the_requested_backend_is_tried();
    test_labels();
    test_black_first_frames_are_not_dark();
    test_covered_lens_is_dark();
    test_camera_without_pictures_is_not_listed();
    test_quality_sees_blur_and_brightness();
    return kg_test_result("camera_capture");
}
