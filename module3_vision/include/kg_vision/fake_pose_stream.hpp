/**
 * @file fake_pose_stream.hpp
 * @brief A PoseStream without a camera: a person doing squats, seen from their
 * left side.
 *
 * For building and testing the users of the contract. The landmarks, the world
 * landmarks and the angles of a frame describe the same leg.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_VISION_FAKE_POSE_STREAM_HPP
#define KG_VISION_FAKE_POSE_STREAM_HPP

#include "kg_vision/pose_stream.hpp"

namespace kg_vision {

struct FakePoseOptions {
    double max_knee_deg = 90.0;  ///< Knee flexion runs from 0 to this and back
    double period_s = 4.0;       ///< Duration of one squat
    double knee_error_deg = 0.0; ///< Added to the angles: a "camera error" to compare
    double absent_every_s = 0.0; ///< The person leaves the picture this often, 0 = never ...
    double absent_for_s = 1.0;   ///< ... at the end of each interval, for this long
    std::string open_error;      ///< Not empty: open() throws this message
    bool realtime = true;        ///< False: read() does not wait and t advances by 1 / fps
};

class FakePoseStream final : public PoseStream {
public:
    explicit FakePoseStream(const PoseStreamOptions &options = {},
                            const FakePoseOptions &fake = {});

    std::string open() override;
    std::optional<PoseFrame> read() override;
    void set_side(SideMode side) override;
    void set_smoothing(const SmoothingSettings &smoothing) override;
    void close() noexcept override;

    /** Knee flexion shown @p elapsed_s after open(), without the added error. */
    double knee_at(double elapsed_s) const;

private:
    PoseStreamOptions options_;
    FakePoseOptions fake_;
    bool open_ = false;
    double start_ = 0.0;
    long long frame_ = 0;
};

/** The fake counterpart of list_cameras(). */
std::vector<CameraInfo> list_fake_cameras(int max_index = kMaxCameraIndex);

} // namespace kg_vision

#endif // KG_VISION_FAKE_POSE_STREAM_HPP
