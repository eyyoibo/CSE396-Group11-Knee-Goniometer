/**
 * @file display_smoother.c
 * @brief Causal smoothing of one displayed angle, see display_smoother.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "display_smoother.h"

#include <math.h>
#include <string.h>

#include "kg/landmark_filter.h"

double kg_rate_meter_tick(kg_rate_meter_t *meter, double now)
{
    meter->times[meter->next] = now;
    meter->next = (meter->next + 1) % KG_RATE_WINDOW;
    if (meter->count < KG_RATE_WINDOW) {
        meter->count++;
    }
    return kg_rate_meter_rate(meter);
}

double kg_rate_meter_rate(const kg_rate_meter_t *meter)
{
    if (meter->count < 2) {
        return 0.0;
    }
    const size_t newest = (meter->next + KG_RATE_WINDOW - 1) % KG_RATE_WINDOW;
    const size_t oldest = (meter->next + KG_RATE_WINDOW - meter->count) % KG_RATE_WINDOW;
    const double span = meter->times[newest] - meter->times[oldest];
    return span > 0.0 ? (double)(meter->count - 1) / span : 0.0;
}

bool kg_rate_meter_ready(const kg_rate_meter_t *meter)
{
    return meter->count == KG_RATE_WINDOW;
}

kg_status_t kg_display_smoother_init(kg_display_smoother_t *s, const kg_smoothing_t *settings,
                                     double fs, double *median_buffer)
{
    kg_status_t status = KG_OK;

    memset(s, 0, sizeof *s);
    s->last_valid_t = -INFINITY;
    s->has_median = settings->median_window > 1;
    s->has_low_pass = settings->cutoff_hz > 0.0;
    s->has_adaptive = settings->angle_min_cutoff_hz > 0.0;
    if (s->has_median) {
        status = kg_median_init(&s->median, median_buffer, settings->median_window,
                                KG_FILTER_RESET_GAP);
    }
    if (status == KG_OK && s->has_low_pass) {
        fs = fmin(fmax(fs, KG_MIN_SAMPLE_RATE_HZ), KG_MAX_SAMPLE_RATE_HZ);
        status = kg_butterworth_init(&s->low_pass,
                                     fmin(settings->cutoff_hz, KG_MAX_CUTOFF_RATIO * fs), fs,
                                     KG_FILTER_RESET_GAP);
        s->low_pass.cutoff_hz = settings->cutoff_hz; /* what a redesign aims for */
    }
    if (status == KG_OK && s->has_adaptive) {
        status = kg_one_euro_init(&s->adaptive, settings->angle_min_cutoff_hz,
                                  settings->angle_beta, KG_ANGLE_D_CUTOFF_HZ, KG_ONE_EURO_HOLD);
    }
    s->fs = fs > 0.0 ? fs : 30.0;
    return status;
}

double kg_display_smoother_update(kg_display_smoother_t *s, double value, double t)
{
    if (isnan(t)) {
        s->clock += 1.0 / s->fs;
        t = s->clock;
    }
    if (s->has_median) {
        value = kg_median_update(&s->median, value);
    }
    if (s->has_low_pass) {
        value = kg_butterworth_update(&s->low_pass, value);
    }
    if (s->has_adaptive && isfinite(value)) {
        if (t - s->last_valid_t > KG_LANDMARK_RESET_GAP_S) {
            kg_one_euro_reset(&s->adaptive); /* do not blend in an angle from before a gap */
        }
        s->last_valid_t = t;
        value = kg_one_euro_update(&s->adaptive, value, t);
    }
    return value;
}

bool kg_display_smoother_set_rate(kg_display_smoother_t *s, double fs)
{
    return s->has_low_pass && kg_butterworth_set_sample_rate(&s->low_pass, fs);
}
