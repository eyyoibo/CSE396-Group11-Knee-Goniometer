/**
 * @file frame_view.cpp
 * @brief Picture of the live window, see frame_view.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "frame_view.hpp"

#include <algorithm>

#include <opencv2/imgproc.hpp>

#include "overlay.hpp"
#include "side_panel.hpp"

namespace kg_vision {

FrameView::FrameView(bool show_panel, int panel_every)
    : show_panel_(show_panel), panel_every_(std::max(1, panel_every))
{
    kg_panel_init(&panel_, KG_PANEL_HISTORY_S);
    kg_steady_readout_init(&knee_readout_, KG_STEADY_THRESHOLD_DEG);
    kg_steady_readout_init(&ankle_readout_, KG_STEADY_THRESHOLD_DEG);
}

FrameView::~FrameView()
{
    kg_panel_free(&panel_);
}

const cv::Mat &FrameView::draw(cv::Mat &video, const ViewInput &in)
{
    /* Whole-degree numbers that change only when the angle really moved. */
    const double knee = kg_steady_readout_update(&knee_readout_, in.knee);
    const double ankle = kg_steady_readout_update(&ankle_readout_, in.ankle);

    draw_overlay(video, in.leg, knee, ankle, in.fps);
    if (!in.hint.empty()) {
        const int h = video.rows;
        cv::rectangle(video, { 0, h - 34 }, { video.cols, h }, { 0, 0, 0 }, cv::FILLED);
        cv::putText(video, in.hint, { 10, h - 11 }, cv::FONT_HERSHEY_SIMPLEX, 0.5,
                    { 0, 220, 255 }, 1, cv::LINE_AA);
    }
    if (!show_panel_) {
        return video;
    }

    kg_panel_input_t sample{};
    sample.t = in.t;
    sample.angle = in.knee;
    sample.ankle = in.ankle;
    sample.shown = knee;
    sample.ankle_shown = ankle;
    sample.side = in.leg != nullptr ? in.leg->side : KG_SIDE_NONE;
    sample.visibility = in.leg != nullptr ? in.leg->visibility : 0.0;
    sample.fps = in.fps;
    sample.frame = in.frame;
    sample.direction =
        in.leg != nullptr && in.leg->valid ? kg_leg_direction(in.leg->pixels) : 0;
    kg_panel_update(&panel_, &sample);

    const bool redraw = panel_image_.rows != video.rows || in.frame % panel_every_ == 0;
    if (redraw) {
        panel_image_ = render_panel(panel_, video.rows);
        panels_drawn_++;
    }
    canvas_.create(video.rows, video.cols + panel_image_.cols, video.type());
    video.copyTo(canvas_.colRange(0, video.cols));
    panel_image_.copyTo(canvas_.colRange(video.cols, canvas_.cols));
    return canvas_;
}

bool FrameView::key(int code)
{
    code &= 0xFF;
    if (code == 'c') {
        kg_panel_reset_range(&panel_);
    }
    return code != 'q' && code != 27;
}

} // namespace kg_vision
