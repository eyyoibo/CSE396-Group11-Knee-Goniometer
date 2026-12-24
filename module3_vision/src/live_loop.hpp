/**
 * @file live_loop.hpp
 * @brief The live pipeline without its window: camera or video to angles, CSV,
 * recording and run info.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_LIVE_LOOP_HPP
#define KG_LIVE_LOOP_HPP

#include <atomic>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

#include "camera_capture.hpp"
#include "frame_source.hpp"
#include "frame_view.hpp"
#include "pipeline_options.h"
#include "pose_tracker.hpp"
#include "video_recorder.hpp"

namespace kg_vision {

/** Shown after this long without a person: MediaPipe needs head and torso. */
inline constexpr double kNoPersonHintAfter_s = 3.0;
inline constexpr const char *kNoPersonHint =
    "No person found: show the body at least from shoulders to feet";

/**
 * Replays a --record video with the frame times of its CSV.
 *
 * The video is stored at the nominal rate of the camera while the loop may have
 * been slower, so its own clock runs fast. The CSV of the run has one row per
 * recorded picture with the real time.
 */
class RecordedTimestamps : public FrameSource {
public:
    /** @throws std::runtime_error for fewer than two times. */
    RecordedTimestamps(FrameSource &video, std::vector<double> times);

    /** As the video, but with the real mean rate, for the display filters. */
    SourceInfo info() const override;
    bool read(cv::Mat &frame, double &t) override;

    /**
     * False if the video has more pictures than the CSV has times or ended
     * before them. Stopping the replay early is not a mismatch.
     */
    bool frames_matched() const;

private:
    FrameSource &video_;
    std::vector<double> times_;
    std::size_t next_ = 0;
    bool extra_frames_ = false;
    bool video_ended_ = false;
};

/** The window of the live program. */
class Window {
public:
    virtual ~Window() = default;
    /** Shows a frame, on which it may draw. @return false if the user wants to stop. */
    virtual bool show(cv::Mat &frame, const ViewInput &in) = 0;
};

struct LoopResult {
    long frames = 0;
    double duration_s = 0.0; ///< Time of the last frame since the first
};

/**
 * Processes frames until the source ends, the user stops or --duration is over.
 *
 * @param csv, window, recorder NULL if not wanted.
 * @param stop Set by Ctrl+C.
 */
LoopResult process_frames(const kg_pipeline_options_t &options, FrameSource &source,
                          PoseTracker &tracker, std::FILE *csv, Window *window,
                          VideoRecorder *recorder, const std::atomic<bool> &stop, std::FILE *out);

/** Everything the program needs from outside, replaced by the tests. */
struct LiveSetup {
    CaptureSystem capture;
    std::function<std::unique_ptr<PoseDetector>()> make_detector;
    std::function<std::unique_ptr<Window>()> make_window; ///< Not called with --no-display
};

/**
 * The whole run. Messages go to @p out and @p err.
 * @return 0, or 1 if the source could not be opened.
 * @throws MissingFile if the model or the --timestamps CSV does not exist, and
 *         std::exception for other failures; the files are complete up to then.
 */
int run_pipeline(const kg_pipeline_options_t &options, const LiveSetup &setup,
                 const std::atomic<bool> &stop, std::FILE *out, std::FILE *err);

} // namespace kg_vision

#endif // KG_LIVE_LOOP_HPP
