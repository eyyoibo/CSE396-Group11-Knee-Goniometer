/**
 * @file side_panel.hpp
 * @brief Draws the side panel: a leg that bends by the measured angle, the last
 * 10 seconds as a plot and the range since the start.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_SIDE_PANEL_HPP
#define KG_SIDE_PANEL_HPP

#include <opencv2/core.hpp>

#include "panel_state.h"

namespace kg_vision {

/** The panel for a video of this height; it is laid out as 360 x 720 and scaled. */
cv::Mat render_panel(const kg_panel_state_t &state, int height);

} // namespace kg_vision

#endif // KG_SIDE_PANEL_HPP
