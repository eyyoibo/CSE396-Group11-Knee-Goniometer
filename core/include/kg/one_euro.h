/**
 * @file one_euro.h
 * @brief One Euro filter (Casiez, Roussel and Vogel, CHI 2012) for one scalar.
 *
 *   alpha(fc, dt) = 1 / (1 + tau / dt),   tau = 1 / (2 * pi * fc)
 *   dx_hat  = dx_hat + alpha(d_cutoff, dt) * ((x - x_hat_prev) / dt - dx_hat)
 *   fc      = min_cutoff + beta * |dx_hat|
 *   x_hat   = x_hat + alpha(fc, dt) * (x - x_hat)
 *
 * A still signal gets the low min_cutoff (strong smoothing), a moving one a
 * high cutoff (little lag). dt is the real time between samples, so the result
 * does not depend on the frame rate.
 *
 * The only copy: it serves the camera landmarks and the displayed angle
 * (Module 3) and the 3D figure (Module 2), which differ in their parameters
 * and in what a sample without a time step does.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_ONE_EURO_H
#define KG_ONE_EURO_H

#include <stdbool.h>

#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

/** What a sample with dt <= 0 does. */
typedef enum {
    KG_ONE_EURO_HOLD = 0,   /**< Ignored; the last output is returned (Module 3) */
    KG_ONE_EURO_RESTART = 1 /**< The filter restarts from it (Module 2 figure)   */
} kg_one_euro_no_step_t;

typedef struct {
    double min_cutoff_hz;
    double beta;
    double d_cutoff_hz;
    kg_one_euro_no_step_t no_step;
    /* state */
    bool primed; /**< False until the first sample */
    double x;    /**< Last output                  */
    double dx;   /**< Smoothed speed, units/s      */
    double t;    /**< Time of the last sample, s   */
} kg_one_euro_t;

/** @brief Weight of the newest sample of a first-order low-pass filter. */
double kg_low_pass_alpha(double cutoff_hz, double dt);

/**
 * @brief Sets the parameters and clears the state.
 * @return KG_ERR_RANGE unless both cutoffs are > 0 and beta >= 0.
 */
kg_status_t kg_one_euro_init(kg_one_euro_t *filter, double min_cutoff_hz, double beta,
                             double d_cutoff_hz, kg_one_euro_no_step_t no_step);

/** @brief Clears the state; the next sample passes through unchanged. */
void kg_one_euro_reset(kg_one_euro_t *filter);

/**
 * @brief Filters one sample taken at time @p t (seconds).
 *
 * NaN and infinity are returned as they are and leave the state alone. Use
 * either this function or kg_one_euro_update_dt() on a filter, not both.
 */
double kg_one_euro_update(kg_one_euro_t *filter, double x, double t);

/** @brief The same for callers that know the time since the last sample. */
double kg_one_euro_update_dt(kg_one_euro_t *filter, double x, double dt);

#ifdef __cplusplus
}
#endif

#endif /* KG_ONE_EURO_H */
