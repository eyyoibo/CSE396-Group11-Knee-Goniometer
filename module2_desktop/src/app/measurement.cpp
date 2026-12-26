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
    : lastDifference_(kNaN), history_(new kg_encoder_history_t), pairer_(new kg_camera_pairer_t),
      window_(new kg_comparison_window_t), stats_(new kg_link_stats_t)
{
    kg_encoder_history_init(history_.get());
    kg_link_stats_init(stats_.get());
    resetComparison();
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
    cameraCurves_.clear();
    difference_.clear();
    pairedEncoder_.clear();
    pairedCamera_.clear();
    lastDifference_ = kNaN;
    kg_camera_pairer_init(pairer_.get(), kPairWaitSeconds);
    kg_comparison_window_init(window_.get(), kWindowSeconds);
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
    const double a = encoder_.t.empty() ? 0.0 : encoder_.t.back();
    const double b = cameraCurves_.t.empty() ? 0.0 : cameraCurves_.t.back();

    return std::max(a, b);
}

kg_session_row_t Measurement::addPacket(const TelemetryPacket &telemetry)
{
    const kg_packet_t &p = telemetry.packet;
    const double now = telemetry.hostTime;

    kg_link_stats_update(stats_.get(), p.seq, p.timestamp_ms, now);
    kg_encoder_history_add(history_.get(), now, p.timestamp_ms, p.left_angle, p.right_angle);
    processPairs(now);

    const double t = relative(now);
    const bool gap = !encoder_.t.empty() && t - encoder_.t.back() > kGapSeconds;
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

    kg_session_row_t row{};
    row.timestamp_ms = p.timestamp_ms;
    row.seq = p.seq;
    row.left_count = p.left_count;
    row.right_count = p.right_count;
    row.left_angle = p.left_angle;
    row.right_angle = p.right_angle;
    row.camera_side = KG_SIDE_NONE;
    row.camera_angle = row.camera_ankle = row.visibility = kNaN;
    if (camera_ && std::fabs(now - camera_->t) <= kCameraMatchSeconds) {
        row.camera_side = toSide(camera_->side);
        row.camera_angle = camera_->knee;
        row.camera_ankle = camera_->ankle;
        row.visibility = camera_->visibility;
        row.valid = camera_->valid;
    }
    return row;
}

void Measurement::addCamera(const kg_vision::PoseSample &sample, double latency, bool smoothed,
                            bool pair)
{
    const double measured = sample.t - latency;

    camera_ = sample;
    if (pair) {
        kg_camera_pairer_push(pairer_.get(), measured, toSide(sample.side),
                              smoothed ? sample.knee_filtered : sample.knee);
    }
    const double t = relative(measured);
    if (!cameraCurves_.t.empty() && t <= cameraCurves_.t.back()) {
        return; // the latency was just raised: the curve must not run backwards
    }
    cameraCurves_.add(t, {sample.knee_filtered, sample.ankle_filtered});
    cameraCurves_.trim(t - kKeepSeconds);
}

void Measurement::processPairs(double now)
{
    kg_angle_pair_t pair;

    while (kg_camera_pairer_next(pairer_.get(), history_.get(), now, &pair)) {
        kg_comparison_window_add(window_.get(), pair.t, pair.encoder, pair.camera);
        pairedEncoder_.push_back(pair.encoder);
        pairedCamera_.push_back(pair.camera);
        lastDifference_ = pair.camera - pair.encoder;
        const double t = relative(pair.t);
        difference_.add(t, {lastDifference_});
        difference_.trim(t - kKeepSeconds);
    }
}

kg_link_snapshot_t Measurement::link(double now)
{
    kg_link_snapshot_t snapshot;

    kg_link_stats_snapshot(stats_.get(), now, &snapshot);
    return snapshot;
}

double Measurement::windowStats(kg_agreement_t *out) const
{
    return kg_comparison_window_stats(window_.get(), out);
}

void Measurement::sessionStats(kg_agreement_t *out) const
{
    kg_agreement(pairedEncoder_.data(), pairedCamera_.data(), pairedEncoder_.size(), out);
}
