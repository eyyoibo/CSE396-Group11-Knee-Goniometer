/**
 * @file side_panel.cpp
 * @brief Drawing of the side panel, see side_panel.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "side_panel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <opencv2/imgproc.hpp>

namespace kg_vision {

namespace {

constexpr int kBaseWidth = 360, kBaseHeight = 720;

// Blue, green, red
const cv::Scalar kBackground(30, 30, 30);
const cv::Scalar kText(235, 235, 235);
const cv::Scalar kDim(140, 140, 140);
const cv::Scalar kLeg(190, 170, 120);
const cv::Scalar kLegInvalid(100, 100, 100);
const cv::Scalar kJoint(0, 165, 255);
const cv::Scalar kArc(255, 255, 0);
const cv::Scalar kGhost(90, 90, 90);
const cv::Scalar kPlot(0, 255, 128);

cv::Point rounded(const kg_point2_t &p)
{
    return { cvRound(p.x), cvRound(p.y) };
}

void draw_text(cv::Mat &img, const std::string &text, cv::Point at, double scale = 0.5,
               const cv::Scalar &color = kText, int thickness = 1)
{
    cv::putText(img, text, at, cv::FONT_HERSHEY_SIMPLEX, scale, color, thickness, cv::LINE_AA);
}

/** The number, or "--" for NaN. */
std::string number(const char *format, double value)
{
    char text[64];
    if (!std::isfinite(value)) {
        return "--";
    }
    std::snprintf(text, sizeof text, format, value);
    return text;
}

/** Limb that gets thinner: a quadrilateral with these half widths at its ends. */
void draw_limb(cv::Mat &img, const kg_point2_t &a, const kg_point2_t &b, double wa, double wb,
               const cv::Scalar &color)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double distance = std::hypot(dx, dy);
    const double length = distance > 0.0 ? distance : 1.0;
    const double nx = -dy / length, ny = dx / length;
    const std::vector<cv::Point> corners = {
        rounded({ a.x + nx * wa, a.y + ny * wa }), rounded({ b.x + nx * wb, b.y + ny * wb }),
        rounded({ b.x - nx * wb, b.y - ny * wb }), rounded({ a.x - nx * wa, a.y - ny * wa })
    };
    cv::fillPoly(img, std::vector<std::vector<cv::Point>>{ corners }, color, cv::LINE_AA);
}

void draw_gauge(cv::Mat &img, const kg_panel_state_t &state)
{
    constexpr double kThigh = 95.0, kShank = 105.0;
    const kg_point2_t knee = { 180.0, 265.0 };
    const bool valid = std::isfinite(state.angle);
    const double angle = std::clamp(valid ? state.angle : state.last_valid_angle, 0.0, 180.0);
    kg_point2_t p[KG_LEG_POINTS];

    for (const double limit : { state.min_angle, state.max_angle }) { // range since the start
        if (std::isfinite(limit)) {
            kg_panel_leg_points(limit, knee, kThigh, kShank, state.direction, p);
            cv::line(img, rounded(knee), rounded(p[KG_LEG_ANKLE]), kGhost, 2, cv::LINE_AA);
        }
    }
    kg_panel_leg_points(angle, knee, kThigh, kShank, state.direction, p);
    const cv::Scalar &color = valid ? kLeg : kLegInvalid;
    draw_limb(img, p[KG_LEG_HIP], knee, 17, 13, color);
    draw_limb(img, knee, p[KG_LEG_ANKLE], 12, 7, color);
    draw_limb(img, p[KG_LEG_ANKLE], p[KG_LEG_FOOT], 7, 4, color);
    if (valid && angle > 0.0) { // OpenCV measures clockwise from +x: straight down is 90
        cv::ellipse(img, rounded(knee), { 40, 40 }, 0.0, 90.0, 90.0 - state.direction * angle,
                    kArc, 2, cv::LINE_AA);
    }
    cv::circle(img, rounded(knee), 11, valid ? kJoint : kLegInvalid, cv::FILLED, cv::LINE_AA);
}

void draw_plot(cv::Mat &img, const kg_panel_state_t &state)
{
    constexpr int x0 = 45, y0 = 522, x1 = 345, y1 = 652;

    cv::rectangle(img, { x0, y0 }, { x1, y1 }, kDim, 1);
    for (int a = 0; a <= static_cast<int>(KG_PANEL_MAX_ANGLE); a += 30) {
        const int y = cvRound(y1 - a / KG_PANEL_MAX_ANGLE * (y1 - y0));
        cv::line(img, { x0, y }, { x1, y }, { 60, 60, 60 }, 1);
        draw_text(img, std::to_string(a), { x0 - 32, y + 4 }, 0.38, kDim);
    }
    if (state.count == 0) {
        return;
    }
    const kg_panel_sample_t *samples = state.history + state.first;
    const double newest = samples[state.count - 1].t;
    std::vector<std::vector<cv::Point>> lines(1);
    kg_side_t leg = samples[0].leg;
    for (std::size_t i = 0; i < state.count; i++) {
        const kg_panel_sample_t &s = samples[i];
        if (!std::isfinite(s.angle) || s.leg != leg) { // a gap or the other leg
            lines.emplace_back();
            leg = s.leg;
        }
        if (std::isfinite(s.angle)) {
            const double shown = std::clamp(s.angle, 0.0, KG_PANEL_MAX_ANGLE);
            lines.back().push_back(
                rounded({ x1 - (newest - s.t) / state.history_s * (x1 - x0),
                          y1 - shown / KG_PANEL_MAX_ANGLE * (y1 - y0) }));
        }
    }
    lines.erase(std::remove_if(lines.begin(), lines.end(),
                               [](const auto &line) { return line.size() < 2; }),
                lines.end());
    if (!lines.empty()) {
        cv::polylines(img, lines, false, kPlot, 2, cv::LINE_AA);
    }
}

} // namespace

cv::Mat render_panel(const kg_panel_state_t &state, int height)
{
    cv::Mat img(kBaseHeight, kBaseWidth, CV_8UC3, kBackground);
    const char *side = state.side == KG_SIDE_LEFT    ? "Left leg"
                       : state.side == KG_SIDE_RIGHT ? "Right leg"
                                                     : "No leg";
    char text[128];

    draw_text(img, "KNEE ANGLE", { 20, 35 }, 0.7, kText, 2);
    draw_text(img, side, { 240, 35 }, 0.55, kDim);
    draw_text(img, number("%.0f", state.shown) + " deg", { 20, 100 }, 1.5, kText, 3);
    if (!std::isfinite(state.angle)) {
        draw_text(img, "No valid pose", { 200, 95 }, 0.6, { 80, 80, 230 }, 2);
    }
    draw_gauge(img, state);
    draw_text(img, "Min " + number("%.0f", state.min_angle) + "   Max "
                       + number("%.0f", state.max_angle) + "   ROM "
                       + number("%.0f", kg_panel_rom(&state)),
              { 20, 455 }, 0.55);
    draw_text(img, "Ankle " + number("%+.0f", state.ankle_shown) + " deg", { 20, 482 }, 0.55);
    std::snprintf(text, sizeof text, "Last %.0f s", state.history_s);
    draw_text(img, text, { 20, 512 }, 0.45, kDim);
    draw_plot(img, state);
    std::snprintf(text, sizeof text, "FPS %.1f  valid %.0f%%  vis %.2f  #%ld", state.fps,
                  100.0 * kg_panel_valid_ratio(&state), state.visibility, state.frame);
    draw_text(img, text, { 20, 682 }, 0.45);
    draw_text(img, "c: reset min/max    q / ESC: quit", { 20, 708 }, 0.45, kDim);

    if (height == kBaseHeight) {
        return img;
    }
    cv::Mat scaled;
    const int width = cvRound(static_cast<double>(kBaseWidth) * height / kBaseHeight);
    cv::resize(img, scaled, { width, height }, 0.0, 0.0, cv::INTER_AREA);
    return scaled;
}

} // namespace kg_vision
