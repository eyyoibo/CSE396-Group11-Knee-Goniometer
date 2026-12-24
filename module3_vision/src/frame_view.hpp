/**
 * @file frame_view.hpp
 * @brief Picture of the live window: the video with its overlay and the panel.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FRAME_VIEW_HPP
#define KG_FRAME_VIEW_HPP

#include <string>

#include <opencv2/core.hpp>

#include "kg/filters.h"
#include "leg_analysis.h"
#include "panel_state.h"

namespace kg_vision {

/** What the window shows for one frame. */
struct ViewInput {
    const kg_leg_analysis_t *leg = nullptr; ///< NULL if nobody was found
    double knee = 0.0;                      ///< Smoothed angles, NaN = none
    double ankle = 0.0;
    double fps = 0.0;
    double t = 0.0; ///< Seconds since the start
    long frame = 0;
    std::string hint; ///< Written across the bottom of the video
};

/**
 * The state of the panel is updated with every frame, because its plot needs
 * all of them, but it is drawn only every third time: nobody reads its numbers
 * at 30 updates per second.
 */
class FrameView {
public:
    explicit FrameView(bool show_panel, int panel_every = 3);
    ~FrameView();
    FrameView(const FrameView &) = delete;
    FrameView &operator=(const FrameView &) = delete;

    /** Draws onto @p video and returns it with the panel to its right. */
    const cv::Mat &draw(cv::Mat &video, const ViewInput &in);
    /** Handles a key: 'c' clears Min / Max. @return false for 'q' and Escape. */
    bool key(int code);

    const kg_panel_state_t &panel() const { return panel_; }
    long panels_drawn() const { return panels_drawn_; }

private:
    bool show_panel_;
    int panel_every_;
    long panels_drawn_ = 0;
    kg_panel_state_t panel_;
    kg_steady_readout_t knee_readout_, ankle_readout_;
    cv::Mat panel_image_, canvas_;
};

} // namespace kg_vision

#endif // KG_FRAME_VIEW_HPP
