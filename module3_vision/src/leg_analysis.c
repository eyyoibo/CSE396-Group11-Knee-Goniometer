/**
 * @file leg_analysis.c
 * @brief One frame's landmarks to knee and ankle angle, see leg_analysis.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "leg_analysis.h"

#include <math.h>
#include <string.h>

kg_status_t kg_leg_tracker_init(kg_leg_tracker_t *tracker, double visibility_threshold)
{
    kg_side_selector_init(&tracker->selector, KG_SIDE_SWITCH_MARGIN, KG_SIDE_SWITCH_FRAMES);
    return kg_visibility_gate_init(&tracker->gate, visibility_threshold,
                                   fmax(0.0, visibility_threshold - KG_VISIBILITY_HYSTERESIS));
}

static void leg_pixels(const kg_landmark_t *landmarks, const int index[KG_LEG_POINTS], int width,
                       int height, kg_point2_t out[KG_LEG_POINTS])
{
    for (int i = 0; i < KG_LEG_POINTS; i++) {
        out[i] = kg_to_pixels(landmarks[index[i]].x, landmarks[index[i]].y, width, height);
    }
}

static double knee_of(const kg_point2_t p[KG_LEG_POINTS])
{
    return kg_knee_angle(p[KG_LEG_HIP], p[KG_LEG_KNEE], p[KG_LEG_ANKLE]);
}

static double ankle_of(const kg_point2_t p[KG_LEG_POINTS])
{
    return kg_ankle_angle(p[KG_LEG_KNEE], p[KG_LEG_ANKLE], p[KG_LEG_FOOT]);
}

bool kg_leg_analyze(kg_leg_tracker_t *tracker, const kg_landmark_t *landmarks,
                    const kg_landmark_t *smoothed, int width, int height, kg_side_t side,
                    kg_leg_analysis_t *out)
{
    memset(out, 0, sizeof *out);
    out->side = KG_SIDE_NONE;
    out->angle_deg = out->ankle_deg = NAN;
    out->angle_smoothed_deg = out->ankle_smoothed_deg = NAN;
    if (landmarks == NULL) {
        kg_visibility_gate_reset(&tracker->gate);
        return false;
    }

    kg_leg_indices_t leg;
    out->side = side == KG_SIDE_NONE ? kg_side_selector_update(&tracker->selector, landmarks)
                                     : side;
    (void)kg_leg_landmark_indices(out->side, &leg);
    const int index[KG_LEG_POINTS] = { leg.hip, leg.knee, leg.ankle, leg.foot_index };
    double visibility[KG_LEG_POINTS];
    for (int i = 0; i < KG_LEG_POINTS; i++) {
        visibility[i] = landmarks[index[i]].visibility;
    }
    memcpy(out->landmark_visibility, visibility, sizeof out->landmark_visibility);
    out->visibility = fmin(fmin(visibility[KG_LEG_HIP], visibility[KG_LEG_KNEE]),
                           visibility[KG_LEG_ANKLE]);

    leg_pixels(landmarks, index, width, height, out->pixels);
    const double knee = knee_of(out->pixels), ankle = ankle_of(out->pixels);
    double smooth_knee = knee, smooth_ankle = ankle;
    if (smoothed != NULL) {
        leg_pixels(smoothed, index, width, height, out->pixels);
        smooth_knee = knee_of(out->pixels);
        smooth_ankle = ankle_of(out->pixels);
    }

    /* Groups of the gate: 0 left knee, 1 right knee, 2 left ankle, 3 right ankle.
     * Both are updated on every frame, whatever the angles are. */
    const bool knee_visible = kg_visibility_gate_update(&tracker->gate, out->side,
                                                        &visibility[KG_LEG_HIP], 3);
    const bool ankle_visible = kg_visibility_gate_update(&tracker->gate, 2 + out->side,
                                                         &visibility[KG_LEG_KNEE], 3);
    out->valid = knee_visible && isfinite(knee);
    out->ankle_valid = ankle_visible && isfinite(ankle);
    if (out->valid) {
        out->angle_deg = knee;
        out->angle_smoothed_deg = isfinite(smooth_knee) ? smooth_knee : NAN;
    }
    if (out->ankle_valid) {
        out->ankle_deg = ankle;
        out->ankle_smoothed_deg = isfinite(smooth_ankle) ? smooth_ankle : NAN;
    }
    return true;
}

void kg_leg_scale(kg_leg_analysis_t *analysis, double scale)
{
    for (int i = 0; i < KG_LEG_POINTS; i++) {
        analysis->pixels[i].x *= scale;
        analysis->pixels[i].y *= scale;
    }
}
