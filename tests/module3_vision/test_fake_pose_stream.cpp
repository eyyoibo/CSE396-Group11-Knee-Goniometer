/**
 * @file test_fake_pose_stream.cpp
 * @brief The fake camera keeps the promises of kg_vision/pose_stream.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <cmath>
#include <stdexcept>

#include "kg_test.h"
#include "kg_vision/fake_pose_stream.hpp"

using namespace kg_vision;

namespace {

FakePoseOptions stepped()
{
    FakePoseOptions fake;
    fake.realtime = false;
    return fake;
}

/** Flexion between a-b and b-c, 0 = straight, as Module 3 computes the knee. */
double flexion(const Landmark &a, const Landmark &b, const Landmark &c, double aspect)
{
    const double ux = (a.x - b.x) * aspect, uy = a.y - b.y;
    const double vx = (c.x - b.x) * aspect, vy = c.y - b.y;
    const double cosine = (ux * vx + uy * vy) / (std::hypot(ux, uy) * std::hypot(vx, vy));
    return 180.0 - std::acos(std::fmax(-1.0, std::fmin(1.0, cosine))) * 180.0 / std::acos(-1.0);
}

void test_angles_match_the_landmarks()
{
    FakePoseStream stream({}, stepped());
    double lowest = 1e9, highest = -1e9;

    stream.open();
    for (int k = 0; k < 120; k++) {
        const auto frame = stream.read();
        if (!CHECK(frame.has_value()) || !CHECK(frame->sample.landmarks.has_value())
            || !CHECK(frame->sample.world_landmarks.has_value())) {
            return;
        }
        const PoseSample &s = frame->sample;
        const Landmarks &image = *s.landmarks, &world = *s.world_landmarks;
        CHECK(s.valid && s.ankle_valid && s.side == Side::Left);
        CHECK_NEAR(s.knee, stream.knee_at(k / 30.0), 1e-9);
        for (std::size_t right = 0; right < 2; right++) {
            // acos() near a straight leg turns rounding into about 1e-6 deg
            CHECK_NEAR(flexion(image[23 + right], image[25 + right], image[27 + right],
                               s.frame_aspect), s.knee, 1e-5);
            CHECK_NEAR(flexion(world[23 + right], world[25 + right], world[27 + right], 1.0),
                       s.knee, 1e-5);
            CHECK_NEAR(flexion(image[25 + right], image[27 + right], image[31 + right],
                               s.frame_aspect) - 90.0, s.ankle, 1e-5);
        }
        for (const Landmark &p : image) {
            CHECK(p.x > 0.02 && p.x < 0.98 && p.y > 0.02 && p.y < 0.98);
        }
        lowest = std::fmin(lowest, s.knee);
        highest = std::fmax(highest, s.knee);
    }
    CHECK_NEAR(lowest, 0.0, 1e-9);
    CHECK_NEAR(highest, 90.0, 1e-9);
}

void test_time_and_preview()
{
    PoseStreamOptions options;
    options.width = 1280;
    options.height = 720;
    options.preview_width = 320;
    FakePoseStream stream(options, stepped());

    const double before = clock_seconds();
    stream.open();
    const auto first = stream.read(), second = stream.read();
    CHECK(first->sample.t >= before && first->sample.t <= clock_seconds());
    CHECK_NEAR(second->sample.t - first->sample.t, 1.0 / 30.0, 1e-6);
    CHECK_NEAR(first->sample.frame_aspect, 16.0 / 9.0, 1e-12);
    CHECK(first->preview.width == 320 && first->preview.height == 180);
    CHECK(first->preview.rgb.size() == 320u * 180u * 3u);
}

void test_realtime_frames_arrive_at_the_frame_rate()
{
    FakePoseStream stream;

    stream.open();
    const double start = clock_seconds();
    for (int k = 0; k < 7; k++) {
        stream.read();
    }
    CHECK(clock_seconds() - start > 0.15); // the seventh frame is due after 0.2 s
}

void test_absent_person()
{
    FakePoseOptions fake = stepped();
    fake.absent_every_s = 2.0;
    fake.absent_for_s = 0.5;
    FakePoseStream stream({}, fake);
    int absent = 0;

    stream.open();
    for (int k = 0; k < 60; k++) {
        const PoseSample s = stream.read()->sample;
        if (s.side == Side::None) {
            absent++;
            CHECK(!s.valid && !s.ankle_valid && std::isnan(s.knee) && std::isnan(s.ankle));
            CHECK(std::isnan(s.knee_filtered) && std::isnan(s.ankle_filtered));
            CHECK(!s.landmarks && !s.world_landmarks && s.visibility == 0.0);
        }
    }
    CHECK(absent == 15);
}

void test_side_and_error()
{
    FakePoseOptions fake = stepped();
    fake.knee_error_deg = 2.0;
    FakePoseStream stream({}, fake);

    stream.open();
    CHECK_NEAR(stream.read()->sample.knee, 2.0, 1e-12);
    stream.set_side(SideMode::Right);
    CHECK(stream.read()->sample.side == Side::Right);
    stream.set_side(SideMode::Auto);
    CHECK(stream.read()->sample.side == Side::Left);
    CHECK_TEXT(side_name(Side::Right), "right");
    CHECK_TEXT(side_name(Side::None), "");
}

void test_open_and_close()
{
    FakePoseStream stream({}, stepped());
    CHECK(!stream.read().has_value());
    CHECK(stream.open() == "640x480 @ 30 FPS; fake camera");
    CHECK(stream.read().has_value());
    stream.close();
    stream.close();
    CHECK(!stream.read().has_value());

    FakePoseOptions fake;
    fake.open_error = "Could not open camera 1.";
    FakePoseStream broken({}, fake);
    bool thrown = false;
    try {
        broken.open();
    } catch (const std::runtime_error &error) {
        thrown = std::string(error.what()) == fake.open_error;
    }
    CHECK(thrown);
    CHECK(list_fake_cameras().size() == 1 && list_fake_cameras(-1).empty());
}

} // namespace

int main()
{
    test_angles_match_the_landmarks();
    test_time_and_preview();
    test_realtime_frames_arrive_at_the_frame_rate();
    test_absent_person();
    test_side_and_error();
    test_open_and_close();
    return kg_test_result("fake_pose_stream");
}
