/**
 * @file overlay.cpp
 * @brief Drawing on the camera picture, see overlay.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "overlay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <opencv2/imgproc.hpp>

namespace kg_vision {

namespace {

// Blue, green, red
const cv::Scalar kBone(0, 255, 128);
const cv::Scalar kJoint(0, 165, 255);
const cv::Scalar kArc(255, 255, 0);
const cv::Scalar kFoot(0, 200, 255);
const cv::Scalar kText(255, 255, 255);
const cv::Scalar kPanel(40, 40, 40);
constexpr int kBoneThickness = 3;
constexpr int kJointRadius = 6;
constexpr double kPanelAlpha = 0.7;
constexpr int kFont = cv::FONT_HERSHEY_SIMPLEX;

double degrees(double radians)
{
    return radians * 180.0 / 3.14159265358979323846;
}

cv::Point rounded(const kg_point2_t &p)
{
    return { cvRound(p.x), cvRound(p.y) };
}

} // namespace

void draw_angle_arc(cv::Mat &frame, cv::Point hip, cv::Point knee, cv::Point ankle, double angle)
{
    const cv::Point thigh = hip - knee, shank = ankle - knee;
    const double shank_length = std::hypot(shank.x, shank.y);
    if (!std::isfinite(angle) || angle <= 0.0 || thigh == cv::Point() || shank_length == 0.0) {
        return;
    }
    const double from = degrees(std::atan2(thigh.y, thigh.x));
    const double to = degrees(std::atan2(shank.y, shank.x));
    double turn = std::fmod(to - from + 180.0, 360.0);
    turn += (turn < 0.0 ? 360.0 : 0.0) - 180.0;
    const double sweep = std::min(angle, 180.0);
    const double start = turn >= 0.0 ? from : from - sweep;
    const double end = turn >= 0.0 ? from + sweep : from;
    const int radius = std::max(1, cvRound(shank_length * 0.25));
    cv::ellipse(frame, knee, { radius, radius }, 0.0, start, end, kArc, kBoneThickness);
}

void draw_info_panel(cv::Mat &frame, double angle, double visibility, double fps)
{
    const cv::Point corner(frame.cols - 260, 20);
    const cv::Rect box = cv::Rect(corner, cv::Size(241, 101)) & cv::Rect({ 0, 0 }, frame.size());
    char text[64];

    if (!box.empty()) {
        cv::Mat area = frame(box);
        cv::addWeighted(cv::Mat(area.size(), area.type(), kPanel), kPanelAlpha, area,
                        1.0 - kPanelAlpha, 0.0, area);
    }
    std::snprintf(text, sizeof text, "Knee Angle: %.0f deg", angle);
    cv::putText(frame, text, corner + cv::Point(12, 30), kFont, 0.55, kText, 1);
    std::snprintf(text, sizeof text, "Visibility: %.2f", visibility);
    cv::putText(frame, text, corner + cv::Point(12, 55), kFont, 0.55, kText, 1);
    std::snprintf(text, sizeof text, "Process FPS: %.1f", fps);
    cv::putText(frame, text, corner + cv::Point(12, 80), kFont, 0.55, kText, 1);
}

void draw_overlay(cv::Mat &frame, const kg_leg_analysis_t *leg, double knee, double ankle,
                  double fps)
{
    if (leg != nullptr) {
        cv::Point p[KG_LEG_POINTS];
        std::transform(leg->pixels, leg->pixels + KG_LEG_POINTS, p, rounded);
        cv::line(frame, p[KG_LEG_HIP], p[KG_LEG_KNEE], kBone, kBoneThickness);
        cv::line(frame, p[KG_LEG_KNEE], p[KG_LEG_ANKLE], kBone, kBoneThickness);
        for (const cv::Point &joint : p) {
            cv::circle(frame, joint, kJointRadius, kJoint, cv::FILLED);
        }
        if (leg->ankle_valid) {
            cv::line(frame, p[KG_LEG_ANKLE], p[KG_LEG_FOOT], kFoot, 3);
            cv::circle(frame, p[KG_LEG_FOOT], 6, kFoot, cv::FILLED);
            if (std::isfinite(ankle)) {
                char text[64];
                std::snprintf(text, sizeof text, "Ankle: %+.0f deg", ankle);
                cv::putText(frame, text, p[KG_LEG_ANKLE] + cv::Point(12, 28), kFont, 0.7, kFoot,
                            2);
            }
        }
        if (leg->valid) {
            draw_angle_arc(frame, p[KG_LEG_HIP], p[KG_LEG_KNEE], p[KG_LEG_ANKLE], knee);
        }
        cv::putText(frame, leg->side == KG_SIDE_LEFT ? "Side: left" : "Side: right", { 20, 40 },
                    kFont, 0.8, kText, 2);
    }
    draw_info_panel(frame, std::isfinite(knee) ? knee : 0.0, leg != nullptr ? leg->visibility : 0.0,
                    fps);
}

} // namespace kg_vision
