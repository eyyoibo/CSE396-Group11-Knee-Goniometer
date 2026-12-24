/**
 * @file test_drawing.cpp
 * @brief Overlay, side panel and the picture of the live window.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <cmath>

#include "frame_view.hpp"
#include "kg_test.h"
#include "overlay.hpp"
#include "side_panel.hpp"

using namespace kg_vision;

namespace {

bool same(const cv::Mat &a, const cv::Mat &b)
{
    return a.size() == b.size() && cv::norm(a, b, cv::NORM_INF) == 0.0;
}

cv::Mat black(int width, int height)
{
    return cv::Mat::zeros(height, width, CV_8UC3);
}

/* ---- Arc at the knee ---- */

void test_arc()
{
    cv::Mat frame = black(640, 480);
    draw_angle_arc(frame, { 320, 100 }, { 320, 240 }, { 420, 340 }, 45.0);
    CHECK(!same(frame, black(640, 480)));

    frame = black(640, 480);
    draw_angle_arc(frame, { 320, 240 }, { 320, 240 }, { 420, 340 }, 45.0); // no thigh
    draw_angle_arc(frame, { 320, 100 }, { 320, 240 }, { 320, 240 }, 45.0); // no shank
    draw_angle_arc(frame, { 320, 100 }, { 320, 240 }, { 420, 340 }, 0.0);
    draw_angle_arc(frame, { 320, 100 }, { 320, 240 }, { 420, 340 }, NAN);
    CHECK(same(frame, black(640, 480)));
}

void test_overlay_fits_any_size()
{
    for (const cv::Size size : { cv::Size(640, 480), cv::Size(120, 60), cv::Size(1, 1) }) {
        cv::Mat frame = black(size.width, size.height);
        draw_overlay(frame, nullptr, NAN, NAN, 30.0);
        CHECK(frame.size() == size);
    }
}

/* ---- Panel ---- */

struct Panel {
    kg_panel_state_t state;
    Panel() { kg_panel_init(&state, KG_PANEL_HISTORY_S); }
    ~Panel() { kg_panel_free(&state); }
    void add(double t, double angle, kg_side_t side = KG_SIDE_RIGHT)
    {
        kg_panel_input_t in{};
        in.t = t;
        in.angle = in.shown = angle;
        in.ankle = in.ankle_shown = NAN;
        in.side = side;
        kg_panel_update(&state, &in);
    }
};

void test_panel_size_and_empty_states()
{
    Panel panel;
    for (const int height : { 720, 480, 1080 }) {
        const cv::Mat img = render_panel(panel.state, height);
        CHECK(img.size() == cv::Size(cvRound(360.0 * height / 720), height));
        CHECK(img.type() == CV_8UC3);
    }
    panel.add(0.0, NAN, KG_SIDE_NONE);
    CHECK(!render_panel(panel.state, 720).empty());
}

void test_drawing_follows_the_angle()
{
    Panel a, b;
    a.add(0.0, 20.0);
    b.add(0.0, 110.0);
    CHECK(!same(render_panel(a.state, 720), render_panel(b.state, 720)));
}

/** Pixels of the plot line: green on dark grey. */
int line_pixels(const kg_panel_state_t &state)
{
    const cv::Mat plot = render_panel(state, 720)(cv::Rect(45, 522, 301, 131));
    cv::Mat channel;
    cv::extractChannel(plot, channel, 1);
    return cv::countNonZero(channel > 200);
}

void test_plot_line_breaks_at_a_leg_change()
{
    Panel same_leg, switched;
    const double angles[] = { 30.0, 30.0, 120.0, 120.0 };
    for (int i = 0; i < 4; i++) {
        same_leg.add(i / 10.0, angles[i]);
        switched.add(i / 10.0, angles[i], i < 2 ? KG_SIDE_RIGHT : KG_SIDE_LEFT);
    }
    CHECK(line_pixels(switched.state) > 0);
    CHECK(line_pixels(switched.state) < line_pixels(same_leg.state));
}

/* ---- Live window ---- */

kg_leg_analysis_t bent_leg()
{
    kg_leg_analysis_t leg{};
    leg.side = KG_SIDE_RIGHT;
    leg.visibility = 0.9;
    leg.angle_deg = 45.0;
    leg.valid = true;
    leg.pixels[KG_LEG_HIP] = { 300, 100 };
    leg.pixels[KG_LEG_KNEE] = { 300, 250 };
    leg.pixels[KG_LEG_ANKLE] = { 400, 350 };
    leg.pixels[KG_LEG_FOOT] = { 430, 350 };
    return leg;
}

ViewInput input(const kg_leg_analysis_t *leg, double knee, long frame)
{
    ViewInput in;
    in.leg = leg;
    in.knee = knee;
    in.ankle = NAN;
    in.fps = 30.0;
    in.t = frame / 30.0;
    in.frame = frame;
    return in;
}

void test_panel_is_right_of_the_video_and_keys_work()
{
    const kg_leg_analysis_t leg = bent_leg();
    FrameView view(true);
    cv::Mat video = black(640, 480);
    CHECK(view.draw(video, input(&leg, 45.0, 0)).size() == cv::Size(640 + 240, 480));
    CHECK(view.panel().direction == 1 && view.panel().max_angle == 45.0);
    CHECK(view.key('c'));
    CHECK(std::isnan(view.panel().max_angle)); // cleared by 'c'
    CHECK(view.key(-1));
    CHECK(!view.key('q') && !view.key(27));
}

void test_panel_is_drawn_every_third_time()
{
    const kg_leg_analysis_t leg = bent_leg();
    FrameView view(true, 3);
    const long expected[] = { 1, 1, 1, 2, 2, 2, 3 };
    for (long i = 0; i < 7; i++) {
        cv::Mat video = black(640, 480);
        view.draw(video, input(&leg, 45.0 + i, i));
        CHECK(view.panels_drawn() == expected[i]);
    }
    CHECK(view.panel().frame == 6); // the state still saw every frame
}

void test_no_panel_shows_the_video_only()
{
    FrameView view(false);
    cv::Mat video = black(640, 480);
    CHECK(view.draw(video, input(nullptr, NAN, 0)).size() == cv::Size(640, 480));
}

void test_whole_degrees_do_not_flicker()
{
    const kg_leg_analysis_t leg = bent_leg();
    FrameView view(true);
    for (const double angle : { 44.6, 44.4, 44.7, 44.3 }) { // rounding alone gives 45 44 45 44
        cv::Mat video = black(640, 480);
        view.draw(video, input(&leg, angle, 0));
        CHECK(view.panel().shown == 45.0);
        CHECK(view.panel().angle == angle);
    }
}

} // namespace

int main()
{
    test_arc();
    test_overlay_fits_any_size();
    test_panel_size_and_empty_states();
    test_drawing_follows_the_angle();
    test_plot_line_breaks_at_a_leg_change();
    test_panel_is_right_of_the_video_and_keys_work();
    test_panel_is_drawn_every_third_time();
    test_no_panel_shows_the_video_only();
    test_whole_degrees_do_not_flicker();
    return kg_test_result("drawing");
}
