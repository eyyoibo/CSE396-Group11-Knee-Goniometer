/**
 * @file measurement.hpp
 * @brief The numbers of a running measurement: encoder packets and camera
 * samples come in, curves, statistics and CSV rows come out. No widgets.
 *
 * All times are seconds of kg_vision::clock_seconds(); the curves start at 0
 * with the first sample.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_MEASUREMENT_HPP
#define KG_DESKTOP_APP_MEASUREMENT_HPP

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

#include "device/device_link.hpp"
#include "kg/agreement.h"
#include "kg/comparison.h"
#include "kg/link_stats.h"
#include "kg/session_csv.h"
#include "kg_vision/pose_stream.hpp"

/** Curves with a common time axis; NaN = gap. Only the last seconds are kept. */
template <std::size_t N>
struct Curves {
    std::vector<double> t;
    std::vector<double> y[N];

    void clear()
    {
        t.clear();
        for (auto &column : y) {
            column.clear();
        }
    }
    void add(double time, const double (&values)[N])
    {
        t.push_back(time);
        for (std::size_t i = 0; i < N; i++) {
            y[i].push_back(values[i]);
        }
    }
    /** Removes what is older than @p from, in steps so that it costs little. */
    void trim(double from)
    {
        std::size_t old = 0;
        while (old < t.size() && t[old] < from) {
            old++;
        }
        if (old < 256 && old < t.size()) {
            return;
        }
        t.erase(t.begin(), t.begin() + std::ptrdiff_t(old));
        for (auto &column : y) {
            column.erase(column.begin(), column.begin() + std::ptrdiff_t(old));
        }
    }
};

class Measurement {
public:
    static constexpr double kPlotSeconds = 10.0;

    /**
     * How long packets may be missing before something is wrong: at least
     * @p shortest seconds, but at a low rate they are far apart anyway.
     */
    static double patience(double shortest, int rateHz);

    /** The second camera is optional; it measures the other leg. */
    static constexpr int kCameras = 2;

    enum EncoderCurve { LeftAngle, RightAngle, LeftCount, RightCount, LeftDelta, RightDelta };
    enum CameraCurve { Knee, Ankle };

    Measurement();

    /** A new connection: everything starts again. */
    void clear();
    /** After a new zero: curves and pairs from before belong to other angles. */
    void forgetAngles();
    void resetComparison();
    void resetLinkStats();

    /** The packet rate the board was told to use. */
    void setRate(int hz);

    /**
     * One packet; returns its CSV row, with the camera sample of the same moment.
     * @param second The cells of the second camera, may be null.
     */
    kg_session_row_t addPacket(const TelemetryPacket &packet,
                               kg_session_camera_t *second = nullptr);

    /**
     * One sample of camera @p slot.
     * @param latency  Delay of the camera, seconds.
     * @param smoothed Compare the smoothed angle instead of the raw one.
     * @param pair     False without a device: there is nothing to compare with.
     */
    void addCamera(int slot, const kg_vision::PoseSample &sample, double latency, bool smoothed,
                   bool pair);
    /** The camera was switched off. */
    void forgetCamera(int slot) { cameras_[slot].sample.reset(); }

    /** Completes the comparisons that are possible by now. */
    void processPairs(double now);

    const std::optional<kg_packet_t> &lastPacket() const { return packet_; }
    /** False if the last packet is so old that its angles are no longer the present ones. */
    bool isFresh(double now) const;
    const std::optional<kg_vision::PoseSample> &lastCamera(int slot) const
    {
        return cameras_[slot].sample;
    }
    const kg_encoder_history_t *history() const { return history_.get(); }

    const Curves<6> &encoderCurves() const { return encoder_; }
    const Curves<2> &cameraCurves(int slot) const { return cameras_[slot].curves; }
    const Curves<1> &differenceCurve(int slot) const { return cameras_[slot].difference; }
    /** The end of the time axis. */
    double latest() const;

    kg_link_snapshot_t link(double now);
    /** The last five seconds; returns the share of valid pairs. */
    double windowStats(int slot, kg_agreement_t *out) const;
    /** Of both cameras since the last reset. Goes over all pairs: not for every frame. */
    void sessionStats(kg_agreement_t *out) const;
    /** Pairs since the last reset, of both cameras. */
    std::size_t pairCount() const;
    const std::vector<double> &pairedEncoder(int slot) const { return cameras_[slot].encoder; }
    const std::vector<double> &pairedCamera(int slot) const { return cameras_[slot].camera; }
    double lastDifference(int slot) const { return cameras_[slot].lastDifference; }

private:
    struct Camera {
        std::optional<kg_vision::PoseSample> sample;
        Curves<2> curves;
        Curves<1> difference;
        std::vector<double> encoder; ///< Pairs with @c camera
        std::vector<double> camera;
        double lastDifference;
        std::size_t pairs; ///< Without the gaps, where the encoder has no angle
        /* large, so not inside the object */
        std::unique_ptr<kg_camera_pairer_t> pairer;
        std::unique_ptr<kg_comparison_window_t> window;
    };

    double relative(double t);
    static kg_session_camera_t cells(const Camera &camera, double now);

    std::optional<double> start_;
    std::optional<kg_packet_t> packet_;
    double packetTime_ = 0.0; ///< Host time of packet_
    int rateHz_ = 50;
    Curves<6> encoder_;
    Camera cameras_[kCameras];
    /* large, so not inside the object */
    std::unique_ptr<kg_encoder_history_t> history_;
    std::unique_ptr<kg_link_stats_t> stats_;
};

#endif // KG_DESKTOP_APP_MEASUREMENT_HPP
