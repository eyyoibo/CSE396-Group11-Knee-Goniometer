/**
 * @file fake_pose_stream.cpp
 * @brief A PoseStream without a camera (see kg_vision/fake_pose_stream.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_vision/fake_pose_stream.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace kg_vision {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kVisibility = 0.95;
constexpr double kFrameHeightsPerMetre = 0.45;

// MediaPipe landmark numbers
constexpr std::size_t kNose = 0, kLeftEar = 7, kRightEar = 8, kLeftShoulder = 11,
                      kLeftElbow = 13, kLeftWrist = 15, kLeftHip = 23, kLeftKnee = 25,
                      kLeftAnkle = 27, kLeftHeel = 29, kLeftToe = 31;

double radians(double degrees)
{
    return degrees * kPi / 180.0;
}

/**
 * World landmarks of a person who faces the right of the picture and bends
 * both knees by @p knee_deg: thigh and shank share the angle, so the body stays
 * above the feet, which stay flat.
 */
Landmarks squat_pose(double knee_deg)
{
    const double half = radians(knee_deg / 2.0);
    Landmarks pose;

    pose.fill({ 0.12, -0.62, 0.0, kVisibility }); // the face: nose, eyes, mouth
    pose[kNose] = { 0.14, -0.62, 0.0, kVisibility };
    pose[kLeftEar] = { 0.02, -0.62, -0.08, kVisibility };
    pose[kRightEar] = { 0.02, -0.62, 0.08, kVisibility };
    for (std::size_t right = 0; right < 2; right++) {
        const double z = right ? 0.09 : -0.09; // the left side is closer to the camera
        const auto put = [&](std::size_t index, double x, double y, double depth) {
            pose[index + right] = { x, y, depth, kVisibility };
        };
        const double knee_x = 0.44 * std::sin(half), knee_y = 0.44 * std::cos(half);
        const double ankle_x = knee_x - 0.42 * std::sin(half);
        const double ankle_y = knee_y + 0.42 * std::cos(half);

        put(kLeftShoulder, 0.0, -0.50, 2.0 * z);
        put(kLeftElbow, 0.10, -0.24, 2.2 * z);
        put(kLeftWrist, 0.28, -0.10, 2.2 * z);
        for (const std::size_t finger : { 17, 19, 21 }) {
            put(finger, 0.34, -0.08, 2.2 * z);
        }
        put(kLeftHip, 0.0, 0.0, z);
        put(kLeftKnee, knee_x, knee_y, z);
        put(kLeftAnkle, ankle_x, ankle_y, z);
        put(kLeftHeel, ankle_x - 0.05, ankle_y + 0.04, z);
        put(kLeftToe, ankle_x + 0.16, ankle_y, z);
    }
    return pose;
}

Landmarks to_image(const Landmarks &world, double aspect)
{
    Landmarks image = world;

    for (Landmark &point : image) {
        point.x = 0.5 + point.x * kFrameHeightsPerMetre / aspect;
        point.y = 0.5 + point.y * kFrameHeightsPerMetre;
        point.z = point.z * kFrameHeightsPerMetre / aspect;
    }
    return image;
}

/** Draws a line as a row of small squares. */
void draw_line(PreviewImage &image, const Landmark &a, const Landmark &b)
{
    const int steps = std::max(image.width, image.height);

    for (int i = 0; i <= steps; i++) {
        const double k = static_cast<double>(i) / steps;
        const int cx = static_cast<int>((a.x + (b.x - a.x) * k) * image.width);
        const int cy = static_cast<int>((a.y + (b.y - a.y) * k) * image.height);
        for (int y = std::max(0, cy - 1); y <= std::min(image.height - 1, cy + 1); y++) {
            for (int x = std::max(0, cx - 1); x <= std::min(image.width - 1, cx + 1); x++) {
                const std::size_t at = 3 * (static_cast<std::size_t>(y) * image.width + x);
                image.rgb[at] = 80;
                image.rgb[at + 1] = 220;
                image.rgb[at + 2] = 120;
            }
        }
    }
}

PreviewImage draw_preview(int width, double aspect, const std::optional<Landmarks> &pose,
                          std::size_t right)
{
    PreviewImage image;

    image.width = width;
    image.height = std::max(1, static_cast<int>(width / aspect));
    image.rgb.assign(static_cast<std::size_t>(image.width) * image.height * 3, 40);
    if (pose) {
        const std::size_t chain[] = { kLeftEar, kLeftShoulder, kLeftHip,
                                      kLeftKnee, kLeftAnkle, kLeftToe };
        for (std::size_t i = 0; i + 1 < std::size(chain); i++) {
            draw_line(image, (*pose)[chain[i] + right], (*pose)[chain[i + 1] + right]);
        }
    }
    return image;
}

} // namespace

FakePoseStream::FakePoseStream(const PoseStreamOptions &options, const FakePoseOptions &fake)
    : options_(options), fake_(fake)
{
}

std::string FakePoseStream::open()
{
    if (!fake_.open_error.empty()) {
        throw std::runtime_error(fake_.open_error);
    }
    open_ = true;
    frame_ = 0;
    start_ = clock_seconds();
    return std::to_string(options_.width) + "x" + std::to_string(options_.height) + " @ "
           + std::to_string(options_.fps) + " FPS; fake camera";
}

double FakePoseStream::knee_at(double elapsed_s) const
{
    return fake_.max_knee_deg * (1.0 - std::cos(2.0 * kPi * elapsed_s / fake_.period_s)) / 2.0;
}

std::optional<PoseFrame> FakePoseStream::read()
{
    if (!open_) {
        return std::nullopt;
    }
    const double elapsed = static_cast<double>(frame_++) / options_.fps;
    if (fake_.realtime) {
        const double wait = start_ + elapsed - clock_seconds();
        if (wait > 0.0) {
            std::this_thread::sleep_for(std::chrono::duration<double>(wait));
        }
    }

    PoseFrame frame;
    PoseSample &sample = frame.sample;
    sample.t = start_ + elapsed;
    sample.fps = options_.fps;
    sample.frame_aspect = static_cast<double>(options_.width) / options_.height;
    const bool absent = fake_.absent_every_s > 0.0
                        && std::fmod(elapsed, fake_.absent_every_s)
                               >= fake_.absent_every_s - fake_.absent_for_s;
    if (!absent) {
        const double knee = knee_at(elapsed);
        sample.side = options_.side == SideMode::Right ? Side::Right : Side::Left;
        sample.knee = sample.knee_filtered = knee + fake_.knee_error_deg;
        // The foot is flat, so the ankle bends by the lean of the shank.
        sample.ankle = sample.ankle_filtered = knee / 2.0 + fake_.knee_error_deg;
        sample.valid = sample.ankle_valid = true;
        sample.visibility = kVisibility;
        sample.world_landmarks = squat_pose(knee);
        sample.landmarks = to_image(*sample.world_landmarks, sample.frame_aspect);
    }
    frame.preview = draw_preview(options_.preview_width, sample.frame_aspect, sample.landmarks,
                                 sample.side == Side::Right ? 1 : 0);
    return frame;
}

void FakePoseStream::set_side(SideMode side)
{
    options_.side = side;
}

void FakePoseStream::set_smoothing(const SmoothingSettings &smoothing)
{
    options_.smoothing = smoothing; // the fake angles have no noise to smooth
}

void FakePoseStream::close() noexcept
{
    open_ = false;
}

std::vector<CameraInfo> list_fake_cameras(int max_index)
{
    if (max_index < 0) {
        return {};
    }
    return { { 0, "Camera 0 - 640x480 @ 30 FPS (fake)" } };
}

} // namespace kg_vision
