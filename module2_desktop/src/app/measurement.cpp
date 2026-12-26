/**
 * @file measurement.cpp
 * @brief See measurement.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/measurement.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kGapSeconds = 0.1;          // a longer pause breaks the curve
constexpr double kCameraMatchSeconds = 0.05; // oldest camera sample in a CSV row
constexpr double kWindowSeconds = 5.0;
constexpr double kPairWaitSeconds = 0.5;
constexpr double kInterpolateSeconds = 0.06; // two lost packets at 50 Hz
constexpr double kFreshSeconds = 0.5;
constexpr double kKeepSeconds = Measurement::kPlotSeconds + 2.0;

kg_side_t toSide(kg_vision::Side side)
{
    switch (side) {
    case kg_vision::Side::Left:
        return KG_LEFT;
    case kg_vision::Side::Right:
        return KG_RIGHT;
    case kg_vision::Side::None:
        break;
    }
    return KG_SIDE_NONE;
}

} // namespace

Measurement::Measurement()
    : history_(new kg_encoder_history_t), stats_(new kg_link_stats_t)
{
    for (Camera &camera : cameras_) {
        camera.pairer = std::make_unique<kg_camera_pairer_t>();
        camera.window = std::make_unique<kg_comparison_window_t>();
    }
    kg_encoder_history_init(history_.get());
    kg_link_stats_init(stats_.get());
    resetComparison();
}

double Measurement::patience(double shortest, int rateHz)
{
    return std::max(shortest, 2.5 / std::max(rateHz, 1));
}

void Measurement::setRate(int hz)
{
    rateHz_ = hz;
    history_->max_gap_s = patience(kInterpolateSeconds, hz);
    for (Camera &camera : cameras_) {
        camera.pairer->max_wait_s = patience(kPairWaitSeconds, hz);
    }
}

bool Measurement::isFresh(double now) const
{
    return packet_ && now - packetTime_ < patience(kFreshSeconds, rateHz_);
}

void Measurement::clear()
{
    packet_.reset();
    resetLinkStats();
    forgetAngles();
}

void Measurement::forgetAngles()
{
    start_.reset();
    encoder_.clear();
    kg_encoder_history_reset(history_.get());
    resetComparison();
}

void Measurement::resetComparison()
{
    for (Camera &camera : cameras_) {
        camera.curves.clear();
        camera.difference.clear();
        camera.encoder.clear();
        camera.pairs = 0;
        camera.camera.clear();
        camera.lastDifference = kNaN;
        kg_camera_pairer_init(camera.pairer.get(), patience(kPairWaitSeconds, rateHz_));
        kg_comparison_window_init(camera.window.get(), kWindowSeconds);
    }
}

void Measurement::resetLinkStats()
{
    kg_link_stats_reset(stats_.get());
}

double Measurement::relative(double t)
{
    if (!start_) {
        start_ = t;
    }
    return t - *start_;
}

double Measurement::latest() const
{
    double end = encoder_.t.empty() ? 0.0 : encoder_.t.back();

    for (const Camera &camera : cameras_) {
        end = std::max(end, camera.curves.t.empty() ? 0.0 : camera.curves.t.back());
    }
    return end;
}

/** The last sample if it belongs to this moment, otherwise empty cells. */
kg_session_camera_t Measurement::cells(const Camera &camera, double now)
{
    if (!camera.sample || std::fabs(now - camera.sample->t) > kCameraMatchSeconds) {
        return {KG_SIDE_NONE, kNaN, kNaN, kNaN, false};
    }
    const kg_vision::PoseSample &s = *camera.sample;
    return {toSide(s.side), s.knee, s.ankle, s.visibility, s.valid};
}

kg_session_row_t Measurement::addPacket(const TelemetryPacket &telemetry,
                                        kg_session_camera_t *second)
{
    const kg_packet_t &p = telemetry.packet;
    const double now = telemetry.hostTime;

    kg_link_stats_update(stats_.get(), p.seq, p.timestamp_ms, now);
    kg_encoder_history_add(history_.get(), now, p.timestamp_ms, p.left_angle, p.right_angle);
    processPairs(now);

    const double t = relative(now);
    const bool gap = !encoder_.t.empty() && t - encoder_.t.back() > patience(kGapSeconds, rateHz_);
    if (gap) {
        encoder_.add(encoder_.t.back() + kGapSeconds / 2, {kNaN, kNaN, kNaN, kNaN, kNaN, kNaN});
    }
    const bool delta = packet_ && !gap;
    encoder_.add(t, {double(p.left_angle), double(p.right_angle), double(p.left_count),
                     double(p.right_count),
                     delta ? double(p.left_count) - double(packet_->left_count) : kNaN,
                     delta ? double(p.right_count) - double(packet_->right_count) : kNaN});
    encoder_.trim(t - kKeepSeconds);
    packet_ = p;
    packetTime_ = now;

    kg_session_row_t row{};
    row.timestamp_ms = p.timestamp_ms;
    row.seq = p.seq;
    row.left_count = p.left_count;
    row.right_count = p.right_count;
    row.left_angle = p.left_angle;
    row.right_angle = p.right_angle;
    const kg_session_camera_t first = cells(cameras_[0], now);
    row.camera_side = first.side;
    row.camera_angle = first.angle;
    row.camera_ankle = first.ankle;
    row.visibility = first.visibility;
    row.valid = first.valid;
    if (second != nullptr) {
        *second = cells(cameras_[1], now);
    }
    return row;
}

void Measurement::addCamera(int slot, const kg_vision::PoseSample &sample, double latency,
                            bool smoothed, bool pair)
{
    Camera &camera = cameras_[slot];
    const double measured = sample.t - latency;

    camera.sample = sample;
    if (pair) {
        kg_camera_pairer_push(camera.pairer.get(), measured, toSide(sample.side),
                              smoothed ? sample.knee_filtered : sample.knee);
    }
    const double t = relative(measured);
    if (!camera.curves.t.empty() && t <= camera.curves.t.back()) {
        return; // the latency was just raised: the curve must not run backwards
    }
    camera.curves.add(t, {sample.knee_filtered, sample.ankle_filtered});
    camera.curves.trim(t - kKeepSeconds);
}

void Measurement::processPairs(double now)
{
    kg_angle_pair_t pair;

    for (Camera &camera : cameras_) {
        while (kg_camera_pairer_next(camera.pairer.get(), history_.get(), now, &pair)) {
            kg_comparison_window_add(camera.window.get(), pair.t, pair.encoder, pair.camera);
            camera.encoder.push_back(pair.encoder);
            camera.camera.push_back(pair.camera);
            camera.lastDifference = pair.camera - pair.encoder;
            camera.pairs += std::isfinite(camera.lastDifference) ? 1 : 0;
            const double t = relative(pair.t);
            camera.difference.add(t, {camera.lastDifference});
            camera.difference.trim(t - kKeepSeconds);
        }
    }
}

kg_link_snapshot_t Measurement::link(double now)
{
    kg_link_snapshot_t snapshot;

    kg_link_stats_snapshot(stats_.get(), now, &snapshot);
    return snapshot;
}

double Measurement::windowStats(int slot, kg_agreement_t *out) const
{
    return kg_comparison_window_stats(cameras_[slot].window.get(), out);
}

std::size_t Measurement::pairCount() const
{
    std::size_t count = 0;

    for (const Camera &camera : cameras_) {
        count += camera.pairs;
    }
    return count;
}

void Measurement::sessionStats(kg_agreement_t *out) const
{
    const Camera &first = cameras_[0];
    const Camera &second = cameras_[1];

    if (second.encoder.empty()) {
        kg_agreement(first.encoder.data(), first.camera.data(), first.encoder.size(), out);
        return;
    }
    std::vector<double> encoder = first.encoder;
    std::vector<double> camera = first.camera;
    encoder.insert(encoder.end(), second.encoder.begin(), second.encoder.end());
    camera.insert(camera.end(), second.camera.begin(), second.camera.end());
    kg_agreement(encoder.data(), camera.data(), encoder.size(), out);
}
