/**
 * @file landmark_filter.h
 * @brief One Euro smoothing of the pose landmarks.
 *
 * Takes the frame-to-frame jitter out of the drawn leg and the displayed angle.
 * The raw landmarks stay the source of the angle that is compared with the
 * encoder.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_LANDMARK_FILTER_H
#define KG_LANDMARK_FILTER_H

#include <stdbool.h>
#include <stddef.h>

#include "kg/one_euro.h"
#include "kg/status.h"
#include "kg/visibility.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Defaults for normalized landmarks (1.0 = one frame width). */
#define KG_LANDMARK_MIN_CUTOFF_HZ 1.0
#define KG_LANDMARK_BETA 2.0
#define KG_LANDMARK_D_CUTOFF_HZ 1.0
/** Longer without a person: do not blend with the old position. */
#define KG_LANDMARK_RESET_GAP_S 0.5

/** Filters on x, y and z of every landmark of one pose. */
typedef struct {
    kg_one_euro_t axis[KG_POSE_LANDMARKS][3];
    double reset_gap_s;
    size_t count;  /**< Landmarks of the last frame */
    double last_t; /**< Time of the last frame, s   */
    bool started;
} kg_landmark_smoother_t;

/** @return KG_ERR_RANGE unless both cutoffs are > 0 and beta >= 0. */
kg_status_t kg_landmark_smoother_init(kg_landmark_smoother_t *s, double min_cutoff_hz,
                                      double beta, double d_cutoff_hz, double reset_gap_s);

/** Restarts every filter, e.g. for a new person or a new camera. */
void kg_landmark_smoother_reset(kg_landmark_smoother_t *s);

/**
 * @brief Smooths the landmarks of the frame taken at time @p t (seconds).
 *
 * Do not call it for a frame without a person. After a gap longer than
 * reset_gap_s, or with another number of landmarks, the filters restart.
 * Visibility is a confidence and not a position: it is copied.
 *
 * @param n   Number of landmarks, at most KG_POSE_LANDMARKS.
 * @param out Receives @p n landmarks; may be @p in.
 * @return KG_ERR_SIZE if @p n is too large.
 */
kg_status_t kg_landmark_smoother_update(kg_landmark_smoother_t *s, const kg_landmark_t *in,
                                        size_t n, double t, kg_landmark_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_LANDMARK_FILTER_H */
