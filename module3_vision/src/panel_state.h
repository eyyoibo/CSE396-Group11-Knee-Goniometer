/**
 * @file panel_state.h
 * @brief Values and geometry of the side panel; the drawing is in side_panel.cpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_PANEL_STATE_H
#define KG_PANEL_STATE_H

#include <stddef.h>

#include "kg/angles.h"
#include "leg_analysis.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Range of the plot, degrees. */
#define KG_PANEL_MAX_ANGLE 150.0
/** Length of the plot, seconds. */
#define KG_PANEL_HISTORY_S 10.0

typedef struct {
    double t;
    double angle;  /**< NaN = not measured */
    kg_side_t leg; /**< Last measured leg  */
} kg_panel_sample_t;

/**
 * @brief What the panel shows.
 *
 * Min / Max cover the valid angles since the start or the last reset; the plot
 * and the share of valid frames cover the last history_s seconds. When the
 * measured leg changes, Min / Max start again and the plot line is broken, so
 * the two knees are never mixed. Frames without a person are not a change.
 */
typedef struct {
    double history_s;
    kg_panel_sample_t *history; /**< Oldest first, history[first .. first + count - 1] */
    size_t first, count, capacity;
    double angle, ankle;
    double shown, ankle_shown; /**< Whole-degree numbers on the screen */
    double last_valid_angle;
    kg_side_t side; /**< Leg of this frame, KG_SIDE_NONE without a person */
    kg_side_t leg;  /**< Last measured leg                                */
    double visibility, fps;
    long frame;
    int direction;  /**< +1: shank drawn to the right, -1: to the left */
    double min_angle, max_angle;
} kg_panel_state_t;

/** One frame for the panel. */
typedef struct {
    double t;
    double angle, ankle;
    double shown, ankle_shown; /**< Numbers to print */
    kg_side_t side;
    double visibility, fps;
    long frame;
    int direction; /**< 0 keeps the previous drawing side */
} kg_panel_input_t;

void kg_panel_init(kg_panel_state_t *panel, double history_s);
void kg_panel_free(kg_panel_state_t *panel);
/** Clears Min / Max (the 'c' key). */
void kg_panel_reset_range(kg_panel_state_t *panel);
/** Adds one frame. */
void kg_panel_update(kg_panel_state_t *panel, const kg_panel_input_t *in);
/** Range of motion, Max - Min; NaN before the first valid frame. */
double kg_panel_rom(const kg_panel_state_t *panel);
/** Share of frames with a valid angle in the plot, 0 .. 1. */
double kg_panel_valid_ratio(const kg_panel_state_t *panel);

/**
 * @brief Which way the shank bends in the picture, so the panel leg matches it.
 *
 * Sign of the cross product of thigh and shank: +1 = to the right when the
 * thigh points up. 0 if the leg is almost straight (about 3 degrees), where the
 * side cannot be told.
 */
int kg_leg_direction(const kg_point2_t pixels[KG_LEG_POINTS]);

/**
 * @brief Joints of the drawn leg (y down).
 *
 * The thigh points straight up from the knee. The shank points down at 0 deg
 * and turns by the angle towards @p direction. The foot is perpendicular to the
 * shank and points away from the bending side.
 */
void kg_panel_leg_points(double angle_deg, kg_point2_t knee, double thigh, double shank,
                         int direction, kg_point2_t out[KG_LEG_POINTS]);

#ifdef __cplusplus
}
#endif

#endif /* KG_PANEL_STATE_H */
