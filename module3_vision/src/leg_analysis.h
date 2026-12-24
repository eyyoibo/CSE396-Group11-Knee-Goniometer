/**
 * @file leg_analysis.h
 * @brief One frame's landmarks to knee and ankle angle.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_LEG_ANALYSIS_H
#define KG_LEG_ANALYSIS_H

#include <stdbool.h>

#include "kg/angles.h"
#include "kg/visibility.h"

#ifdef __cplusplus
extern "C" {
#endif

/** A valid leg stays valid down to this much below the visibility threshold. */
#define KG_VISIBILITY_HYSTERESIS 0.2

enum { KG_LEG_HIP = 0, KG_LEG_KNEE, KG_LEG_ANKLE, KG_LEG_FOOT, KG_LEG_POINTS };

/** What is remembered from frame to frame. */
typedef struct {
    kg_side_selector_t selector;
    kg_visibility_gate_t gate;
} kg_leg_tracker_t;

/** Result for one frame; an angle that was not measured is NaN. */
typedef struct {
    kg_side_t side;
    double visibility; /**< Lowest of hip, knee and ankle */
    bool valid;        /**< Hip, knee and ankle are visible enough */
    bool ankle_valid;  /**< Knee, ankle and foot are visible enough */
    double angle_deg;  /**< Knee flexion from the raw landmarks */
    double ankle_deg;  /**< + dorsiflexion, - plantarflexion */
    double angle_smoothed_deg; /**< The same from the smoothed landmarks, */
    double ankle_smoothed_deg; /**< or equal to the raw ones without them */
    kg_point2_t pixels[KG_LEG_POINTS];              /**< Points to draw */
    double landmark_visibility[KG_LEG_ANKLE + 1];   /**< Hip, knee, ankle */
} kg_leg_analysis_t;

/** @return KG_ERR_RANGE unless 0 <= threshold <= 1. */
kg_status_t kg_leg_tracker_init(kg_leg_tracker_t *tracker, double visibility_threshold);

/**
 * @brief Measures one frame.
 *
 * The raw angles always come from @p landmarks, so the comparison with the
 * encoder sees the unfiltered measurement. The smoothed angles and the points
 * to draw come from @p smoothed. Choice of the leg and validity use the raw
 * visibilities.
 *
 * @param landmarks KG_POSE_LANDMARKS entries, or NULL if nobody was found: a
 *                  returning person must reach the threshold again.
 * @param smoothed  The landmarks after kg_landmark_smoother_update(), or NULL.
 * @param side      The leg to measure, KG_SIDE_NONE = the one facing the camera.
 * @return false if @p landmarks is NULL; @p out then has no side and NaN angles.
 */
bool kg_leg_analyze(kg_leg_tracker_t *tracker, const kg_landmark_t *landmarks,
                    const kg_landmark_t *smoothed, int width, int height, kg_side_t side,
                    kg_leg_analysis_t *out);

/** The same analysis for a picture resized by @p scale. */
void kg_leg_scale(kg_leg_analysis_t *analysis, double scale);

#ifdef __cplusplus
}
#endif

#endif /* KG_LEG_ANALYSIS_H */
