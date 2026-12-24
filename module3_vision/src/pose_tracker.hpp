/**
 * @file pose_tracker.hpp
 * @brief One picture to the measured and the smoothed knee and ankle angle.
 *
 * Shared by the live pipeline and by PoseStream:
 *
 *     picture -> MediaPipe -> landmarks -> camera-facing leg -> raw angles
 *                                 `-> One Euro -> angles -> display smoothing
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_POSE_TRACKER_HPP
#define KG_POSE_TRACKER_HPP

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "display_smoother.h"
#include "kg/landmark_filter.h"
#include "leg_analysis.h"
#include "pose_landmarker.h"

namespace kg_vision {

/** The model, the library or an input file does not exist. */
class MissingFile : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/** Finds a person in a picture; tests supply their own. */
class PoseDetector {
public:
    virtual ~PoseDetector() = default;
    /** Loads the model now instead of with the first picture. */
    virtual void load() {}
    /**
     * @param timestamp_ms Time of the picture, growing from call to call.
     * @throws MissingFile or std::runtime_error if the model cannot be used.
     */
    virtual void detect(const cv::Mat &bgr, std::int64_t timestamp_ms, kg_pose_t &pose) = 0;
};

/** MediaPipe Pose Landmarker; an empty @p model_path selects the default model. */
std::unique_ptr<PoseDetector> make_mediapipe_detector(const std::string &model_path,
                                                      double min_detection, double min_tracking);

struct TrackerSettings {
    kg_side_t side = KG_SIDE_NONE; ///< KG_SIDE_NONE = the leg facing the camera
    double visibility = KG_VISIBILITY_ENTER;
    kg_smoothing_t smoothing{ 0.0, 1, KG_ANGLE_MIN_CUTOFF_HZ, KG_ANGLE_BETA };
    bool landmark_smoothing = true;
    double landmark_min_cutoff_hz = KG_LANDMARK_MIN_CUTOFF_HZ;
    double landmark_beta = KG_LANDMARK_BETA;
};

/** Angles of one picture; NaN where nothing was measured. */
struct TrackedLeg {
    std::optional<kg_leg_analysis_t> leg; ///< Empty if nobody was found
    double knee_filtered = 0.0;           ///< After the display smoothing
    double ankle_filtered = 0.0;
};

class PoseTracker {
public:
    /**
     * @param fps Nominal rate, used until the real one has been measured.
     * @throws std::runtime_error if a filter setting cannot be used.
     */
    PoseTracker(std::unique_ptr<PoseDetector> detector, const TrackerSettings &settings,
                double fps);
    PoseTracker(const PoseTracker &) = delete;
    PoseTracker &operator=(const PoseTracker &) = delete;

    /** Runs the pose detection on the picture taken at @p t (s since the first one). */
    const kg_pose_t &detect(const cv::Mat &bgr, double t);
    /** Angles of the picture that was given to detect() last. */
    TrackedLeg measure(int width, int height, double t);

    void set_side(kg_side_t side) { settings_.side = side; }
    /** Restarts the display smoothing; the landmark filter only if it is switched. */
    void set_smoothing(const kg_smoothing_t &smoothing, bool landmark_smoothing);

private:
    struct DisplayFilter {
        kg_display_smoother_t smoother;
        std::vector<double> median_buffer;
    };

    void make_filters();

    std::unique_ptr<PoseDetector> detector_;
    TrackerSettings settings_;
    double fps_;
    kg_pose_t pose_{};
    kg_leg_tracker_t leg_tracker_{};
    kg_landmark_smoother_t landmark_smoother_{};
    kg_rate_meter_t rate_{};
    DisplayFilter knee_{}, ankle_{};
};

} // namespace kg_vision

#endif // KG_POSE_TRACKER_HPP
