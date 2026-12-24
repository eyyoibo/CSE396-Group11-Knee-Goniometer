/**
 * @file overlay.hpp
 * @brief Draws the measured leg, the angle and the numbers onto a picture.
 *
 * A 2D drawing of the measured angles, not an anatomical model.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_OVERLAY_HPP
#define KG_OVERLAY_HPP

#include <opencv2/core.hpp>

#include "leg_analysis.h"

namespace kg_vision {

/** Arc around the knee from the thigh towards the shank, @p angle degrees long. */
void draw_angle_arc(cv::Mat &frame, cv::Point hip, cv::Point knee, cv::Point ankle, double angle);

/** Half-transparent box with angle, visibility and frame rate at the top right. */
void draw_info_panel(cv::Mat &frame, double angle, double visibility, double fps);

/**
 * The whole overlay.
 * @param leg   NULL if nobody was found.
 * @param knee  Angle to show; NaN = none.
 * @param ankle The same for the ankle.
 */
void draw_overlay(cv::Mat &frame, const kg_leg_analysis_t *leg, double knee, double ankle,
                  double fps);

} // namespace kg_vision

#endif // KG_OVERLAY_HPP
