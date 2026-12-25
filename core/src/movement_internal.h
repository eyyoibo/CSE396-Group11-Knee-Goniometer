/**
 * @file movement_internal.h
 * @brief Internal to libkg: what the movement files share.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_MOVEMENT_INTERNAL_H
#define KG_MOVEMENT_INTERNAL_H

#include "kg/movement.h"

#define KG_POINTS KG_MOVEMENT_POINTS
#define KG_STEP_S (1.0 / KG_MOVEMENT_GRID_HZ)

/* A repetition begins at 20 % of the range of the movement and ends at 15 %. */
#define KG_ENTER 0.20
#define KG_LEAVE 0.15
#define KG_MIN_RANGE_DEG 15.0
#define KG_MIN_REPETITION_S 0.6
#define KG_MAX_REPETITION_S 20.0
#define KG_MAX_GAP_S 0.5         /* a longer hole is not filled                 */
#define KG_ZERO_DOUBTFUL_DEG 8.0 /* a straight leg that reads more than this    */

/**
 * Two repetitions without standing up in between: the leg came back less than halfway
 * and has to bend again by this share of the range. Less is a wobble inside one.
 */
double kg_split_rise(double peak);

/** The angles of a pose in the order of the file. */
#define KG_POSE_FIELDS 12

void kg_pose_to_array(const kg_side_angles_t *pose, double out[KG_POSE_FIELDS]);
kg_side_angles_t kg_pose_from_array(const double in[KG_POSE_FIELDS]);
bool kg_pose_is_finite(const kg_side_angles_t *pose);

double kg_mix(double a, double b, double weight);

/** Median; changes the order of @p values. NaN for none. */
double kg_median(double *values, int count);

/** True for a UUID text: letters, digits and '-', 1 to 36 of them. */
bool kg_movement_id_ok(const char *id);

/** Mean of the measured knees, degrees away from the rest pose; not signed. */
void kg_movement_curve(const kg_movement_t *movement, double out[KG_POINTS]);

/** Value at a position on the points 0 .. count - 1. */
double kg_curve_at(const double *curve, int count, double position);

/* --------------------------------------------------------------- comparison */

/**
 * Compares two curves of KG_POINTS values with a little freedom in time (dynamic
 * time warping, 12 % to each side).
 * @param tolerance Difference that costs nothing, per point of @p wanted.
 * @param partner NULL, or for each point of @p wanted the matching point of @p own.
 * @return Mean difference beyond the tolerance.
 */
double kg_compare_curves(const double *own, const double *wanted, const double *tolerance,
                         int *partner);

/** Channels of the body: directions against the vertical, degrees. */
enum { KG_TRUNK, KG_THIGH, KG_SHANK = KG_THIGH + 2 };

/** A leg that is not seen gives NaN. */
void kg_match_channels(const kg_side_angles_t *pose, const bool leg_seen[2],
                       double out[KG_SCORER_BODY]);

/**
 * Judges the body. @p own and @p wanted hold @p count moments; NaN = not seen.
 * @param seen Share of the samples with a camera pose.
 * @param advice What is wrong, GOOD if nothing.
 */
kg_match_report_t kg_match_body(const kg_movement_t *movement,
                                const double own[][KG_SCORER_BODY],
                                const double wanted[][KG_SCORER_BODY], int count, double seen,
                                kg_advice_t *advice);

#endif /* KG_MOVEMENT_INTERNAL_H */
