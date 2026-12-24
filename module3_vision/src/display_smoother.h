/**
 * @file display_smoother.h
 * @brief Causal smoothing of one displayed angle, and frame rate meters.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DISPLAY_SMOOTHER_H
#define KG_DISPLAY_SMOOTHER_H

#include <stdbool.h>
#include <stddef.h>

#include "kg/filters.h"
#include "kg/one_euro.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Defaults of the adaptive angle filter, from the recorded runs (Module 3 README). */
#define KG_ANGLE_MIN_CUTOFF_HZ 0.2
#define KG_ANGLE_BETA 0.05
#define KG_ANGLE_D_CUTOFF_HZ 0.3

/* ---- Frame rate ---- */

#define KG_RATE_WINDOW 30

/** Frame rate over the last KG_RATE_WINDOW frames. All zero = empty. */
typedef struct {
    double times[KG_RATE_WINDOW]; /**< Ring buffer */
    size_t count;
    size_t next;
} kg_rate_meter_t;

/** Adds a frame taken at @p now (seconds) and returns the rate in Hz. */
double kg_rate_meter_tick(kg_rate_meter_t *meter, double now);
/** Rate without adding a frame, 0 before the second one. */
double kg_rate_meter_rate(const kg_rate_meter_t *meter);
/** True once the window is full, so a rate from a few frames is not used. */
bool kg_rate_meter_ready(const kg_rate_meter_t *meter);

/* ---- Smoothing ---- */

typedef struct {
    double cutoff_hz;           /**< Low-pass filter, 0 = off     */
    size_t median_window;       /**< Running median, 0 or 1 = off */
    double angle_min_cutoff_hz; /**< One Euro filter, 0 = off     */
    double angle_beta;
} kg_smoothing_t;

/**
 * @brief The stages, in this order, each of them optional:
 *
 * 1. a running median removes single-frame spikes;
 * 2. a low-pass Butterworth filter follows the measured frame rate: it is
 *    redesigned when the rate differs by more than 25 % from its design rate,
 *    with the cutoff limited to 0.45 x the rate;
 * 3. an adaptive One Euro filter: strong smoothing while the knee is still,
 *    little lag as soon as it moves. It uses the real times of the frames and
 *    restarts after a gap of more than 0.5 s.
 */
typedef struct {
    bool has_median;
    bool has_low_pass;
    bool has_adaptive;
    kg_median_t median;
    kg_butterworth_t low_pass;
    kg_one_euro_t adaptive;
    double fs;
    double clock;        /**< Own time, for a caller that gives none */
    double last_valid_t;
} kg_display_smoother_t;

/**
 * @param fs            Frame rate expected at the start.
 * @param median_buffer Room for 2 * median_window doubles, kept as long as the
 *                      smoother is used; may be NULL without a median.
 * @return KG_ERR_RANGE or KG_ERR_ARGUMENT if a setting cannot be used.
 */
kg_status_t kg_display_smoother_init(kg_display_smoother_t *s, const kg_smoothing_t *settings,
                                     double fs, double *median_buffer);

/**
 * @brief Smooths the angle of the frame taken at @p t (seconds).
 * @param value NaN = not measured; the result is then NaN too.
 * @param t     NaN = one frame at the design rate after the last call.
 */
double kg_display_smoother_update(kg_display_smoother_t *s, double value, double t);

/** Tells the measured frame rate; true if the low-pass filter was redesigned. */
bool kg_display_smoother_set_rate(kg_display_smoother_t *s, double fs);

#ifdef __cplusplus
}
#endif

#endif /* KG_DISPLAY_SMOOTHER_H */
