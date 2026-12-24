/**
 * @file filters.h
 * @brief Butterworth low-pass (online and zero-phase), running median and the
 * whole-degree readout used on the camera angles.
 *
 * Pure C11, no allocation: every filter is a struct the caller owns. NaN marks
 * a frame without a valid angle; it is passed through and never reaches a
 * filter state.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FILTERS_H
#define KG_FILTERS_H

#include <stdbool.h>
#include <stddef.h>

#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

/** NaN samples in a row after which a filter forgets its history. */
#define KG_FILTER_RESET_GAP 5

/** Limits of kg_butterworth_set_sample_rate(). */
#define KG_MIN_SAMPLE_RATE_HZ 8.0
#define KG_MAX_SAMPLE_RATE_HZ 60.0
#define KG_RATE_TOLERANCE 0.25  /**< redesign when the rate differs by more */
#define KG_MAX_CUTOFF_RATIO 0.45 /**< cutoff at most this x rate (Nyquist: 0.5) */

/** 2nd-order coefficients, normalized to a0 = 1. */
typedef struct {
    double b0, b1, b2;
    double a1, a2;
} kg_biquad_t;

/**
 * @brief 2nd-order low-pass Butterworth coefficients (bilinear transform).
 *
 * With K = tan(pi * cutoff / fs) and n = 1 / (1 + sqrt(2) K + K^2):
 *   b = [K^2 n, 2 K^2 n, K^2 n],  a = [1, 2 (K^2 - 1) n, (1 - sqrt(2) K + K^2) n]
 *
 * @return KG_ERR_RANGE if cutoff_hz is not in (0, fs / 2).
 */
kg_status_t kg_butterworth_design(double cutoff_hz, double fs, kg_biquad_t *out);

/**
 * @brief Causal low-pass Butterworth filter, one sample at a time.
 *
 * Transposed direct form II with two state values. The first valid sample
 * starts the filter in steady state, so the output does not ramp up from 0.
 */
typedef struct {
    kg_biquad_t c;
    double cutoff_hz;           /**< requested cutoff */
    double effective_cutoff_hz; /**< cutoff in use, limited by the rate */
    double fs;                  /**< sample rate the filter is designed for */
    double z1, z2;
    double last; /**< last output, to continue after a redesign */
    int gap;     /**< NaN samples in a row */
    int reset_after_gap;
    bool started;
} kg_butterworth_t;

/** @return KG_ERR_RANGE if cutoff_hz is not in (0, fs / 2). */
kg_status_t kg_butterworth_init(kg_butterworth_t *f, double cutoff_hz, double fs, int reset_after_gap);

/** Clears the state; the next valid sample starts it again. */
void kg_butterworth_reset(kg_butterworth_t *f);

/**
 * @brief Redesigns the filter for a measured sample rate.
 *
 * Nothing happens within 25 % of the design rate, so FPS noise does not
 * redesign it every frame. Otherwise the rate is clamped to 8 - 60 Hz, the
 * cutoff to 0.45 x rate, and the output continues without a jump.
 *
 * @return true if the filter was redesigned.
 */
bool kg_butterworth_set_sample_rate(kg_butterworth_t *f, double fs);

/** Filters one sample; NaN in gives NaN out. */
double kg_butterworth_update(kg_butterworth_t *f, double value);

/**
 * @brief Zero-phase filtering of a whole recording (forwards, then backwards).
 *
 * Offline only, for the camera / encoder comparison. Each run of valid samples
 * is filtered on its own with 9 point-mirrored padding samples on both ends,
 * as SciPy's filtfilt does. NaN stays NaN, and runs of 6 samples or fewer are
 * copied unchanged. @p out may be @p x.
 *
 * @return KG_ERR_RANGE if cutoff_hz is not in (0, fs / 2).
 */
kg_status_t kg_butterworth_zero_phase(const double *x, size_t n, double cutoff_hz, double fs,
                              double *out);

/** Causal running median over the last valid samples; removes single-frame spikes. */
typedef struct {
    double *history; /**< ring buffer, window values */
    double *sorted;  /**< scratch, window values */
    size_t window;
    size_t count;
    size_t next;
    int gap;
    int reset_after_gap;
} kg_median_t;

/**
 * @param buffer Room for 2 * window doubles, owned by the caller and kept as
 *               long as the filter is used.
 * @return KG_ERR_ARGUMENT if window is 0 or buffer is NULL.
 */
kg_status_t kg_median_init(kg_median_t *f, double *buffer, size_t window, int reset_after_gap);
void kg_median_reset(kg_median_t *f);
/** Median of the last valid samples; NaN in gives NaN out. */
double kg_median_update(kg_median_t *f, double value);

/**
 * @brief Whole-degree number for the screen that changes only when the angle
 * has moved at least @c threshold away from the one shown.
 */
typedef struct {
    double threshold;
    double shown; /**< NaN while there is nothing to show */
} kg_steady_readout_t;

#define KG_STEADY_THRESHOLD_DEG 0.8

void kg_steady_readout_init(kg_steady_readout_t *r, double threshold);
double kg_steady_readout_update(kg_steady_readout_t *r, double value);

#ifdef __cplusplus
}
#endif

#endif /* KG_FILTERS_H */
