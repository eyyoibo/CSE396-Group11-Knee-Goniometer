/**
 * @file angles.h
 * @brief Knee and ankle angle from 2D joint points, and interpolation of the
 * camera angle onto encoder timestamps.
 *
 * Pure C11, libc and libm only. Angles are in degrees; "no valid value" is NaN.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_ANGLES_H
#define KG_ANGLES_H

#include <stddef.h>

#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

/** A 2D point, in pixels wherever an angle is computed from it. */
typedef struct {
    double x;
    double y;
} kg_point2_t;

/**
 * @brief Converts a normalized landmark position ([0, 1] on both axes) to pixels.
 *
 * Angles must be computed from pixels: on a non-square frame the normalized
 * axes have different scales. The result is not rounded.
 */
kg_point2_t kg_to_pixels(double x, double y, int width, int height);

/**
 * @brief Knee flexion angle from hip, knee and ankle.
 *
 *   u = hip - knee, v = ankle - knee
 *   angle = 180 - acos(clip(u . v / (|u| |v|), -1, 1))
 *
 * @return Degrees in [0, 180], or NaN if a segment has zero length. NaN and
 *         not 0, so a degenerate frame is never taken for a straight leg.
 */
double kg_knee_angle(kg_point2_t hip, kg_point2_t knee, kg_point2_t ankle);

/**
 * @brief Sagittal ankle angle from knee, ankle and foot index (toe).
 *
 * Positive = dorsiflexion (toes towards the shin), negative = plantarflexion,
 * about 0 in a neutral stance.
 *
 * @return Degrees in [-90, 90], or NaN for degenerate geometry.
 */
double kg_ankle_angle(kg_point2_t knee, kg_point2_t ankle, kg_point2_t foot);

/**
 * @brief Linear interpolation of camera angles at encoder timestamps.
 *
 * A query outside the camera recording gives NaN (no extrapolation), a query
 * exactly on a frame gives that frame's angle, and a query next to a NaN frame
 * gives NaN, so frames without a valid pose are never bridged.
 *
 * @param camera_t     Camera timestamps in seconds, strictly increasing.
 * @param camera_angle Camera angles in degrees, same length.
 * @param n            Number of camera frames; with 0 every result is NaN.
 * @param query_t      Encoder timestamps in seconds, in any order.
 * @param out          Receives @p m interpolated angles.
 * @param m            Number of encoder timestamps.
 * @return KG_ERR_ARGUMENT if the camera timestamps are not strictly increasing.
 */
kg_status_t kg_interpolate_angles(const double *camera_t, const double *camera_angle, size_t n,
                          const double *query_t, double *out, size_t m);

#ifdef __cplusplus
}
#endif

#endif /* KG_ANGLES_H */
