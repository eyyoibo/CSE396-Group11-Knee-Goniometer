/**
 * @file filters.c
 * @brief Filters of the camera angles, see filters.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/filters.h"

#include <math.h>
#include <string.h>

#define KG_PI 3.14159265358979323846
#define ZERO_PHASE_PAD 9      /* SciPy's default: 3 x number of coefficients */
#define ZERO_PHASE_MIN_RUN 7  /* longer than 3 x filter order */

/* ----------------------------------------------------------------
 * Butterworth
 * ---------------------------------------------------------------- */
kg_status_t kg_butterworth_design(double cutoff_hz, double fs, kg_biquad_t *out)
{
    if (!(cutoff_hz > 0.0 && cutoff_hz < 0.5 * fs)) {
        return KG_ERR_RANGE;
    }
    const double k = tan(KG_PI * cutoff_hz / fs);
    const double n = 1.0 / (1.0 + sqrt(2.0) * k + k * k);
    out->b0 = k * k * n;
    out->b1 = 2.0 * out->b0;
    out->b2 = out->b0;
    out->a1 = 2.0 * (k * k - 1.0) * n;
    out->a2 = (1.0 - sqrt(2.0) * k + k * k) * n;
    return KG_OK;
}

/** State as if the input had always been @p value (the DC gain is 1). */
static void set_steady_state(kg_butterworth_t *f, double value)
{
    f->z2 = (f->c.b2 - f->c.a2) * value;
    f->z1 = (f->c.b1 - f->c.a1) * value + f->z2;
    f->started = true;
}

kg_status_t kg_butterworth_init(kg_butterworth_t *f, double cutoff_hz, double fs, int reset_after_gap)
{
    if (kg_butterworth_design(cutoff_hz, fs, &f->c) != KG_OK) {
        return KG_ERR_RANGE;
    }
    f->cutoff_hz = cutoff_hz;
    f->effective_cutoff_hz = cutoff_hz;
    f->fs = fs;
    f->reset_after_gap = reset_after_gap;
    kg_butterworth_reset(f);
    return KG_OK;
}

void kg_butterworth_reset(kg_butterworth_t *f)
{
    f->z1 = 0.0;
    f->z2 = 0.0;
    f->last = NAN;
    f->gap = 0;
    f->started = false;
}

bool kg_butterworth_set_sample_rate(kg_butterworth_t *f, double fs)
{
    if (!isfinite(fs) || fs <= 0.0) {
        return false;
    }
    fs = fmin(fmax(fs, KG_MIN_SAMPLE_RATE_HZ), KG_MAX_SAMPLE_RATE_HZ);
    if (fabs(fs - f->fs) <= KG_RATE_TOLERANCE * f->fs) {
        return false;
    }
    const double cutoff = fmin(f->cutoff_hz, KG_MAX_CUTOFF_RATIO * fs);
    if (kg_butterworth_design(cutoff, fs, &f->c) != KG_OK) {
        return false;
    }
    f->fs = fs;
    f->effective_cutoff_hz = cutoff;
    if (f->started && isfinite(f->last)) {
        set_steady_state(f, f->last);
    }
    return true;
}

double kg_butterworth_update(kg_butterworth_t *f, double value)
{
    if (!isfinite(value)) {
        f->gap++;
        if (f->gap >= f->reset_after_gap) {
            f->started = false;
        }
        return NAN;
    }
    f->gap = 0;
    if (!f->started) {
        set_steady_state(f, value);
    }
    const double y = f->c.b0 * value + f->z1;
    f->z1 = f->c.b1 * value - f->c.a1 * y + f->z2;
    f->z2 = f->c.b2 * value - f->c.a2 * y;
    f->last = y;
    return y;
}

/** Forward-backward filtering in place of one run of finite samples. */
static void zero_phase_run(kg_butterworth_t *f, double *y, size_t n)
{
    double head[ZERO_PHASE_PAD], tail[ZERO_PHASE_PAD];
    const size_t pad = n - 1 < ZERO_PHASE_PAD ? n - 1 : ZERO_PHASE_PAD;

    /* Point-mirrored copies, so the start-up transient falls on the padding. */
    for (size_t k = 0; k < pad; k++) {
        head[k] = 2.0 * y[0] - y[pad - k];
        tail[k] = 2.0 * y[n - 1] - y[n - 2 - k];
    }

    kg_butterworth_reset(f);
    for (size_t k = 0; k < pad; k++) {
        head[k] = kg_butterworth_update(f, head[k]);
    }
    for (size_t k = 0; k < n; k++) {
        y[k] = kg_butterworth_update(f, y[k]);
    }
    for (size_t k = 0; k < pad; k++) {
        tail[k] = kg_butterworth_update(f, tail[k]);
    }

    kg_butterworth_reset(f);
    for (size_t k = pad; k-- > 0;) {
        (void)kg_butterworth_update(f, tail[k]);
    }
    for (size_t k = n; k-- > 0;) {
        y[k] = kg_butterworth_update(f, y[k]);
    }
}

kg_status_t kg_butterworth_zero_phase(const double *x, size_t n, double cutoff_hz, double fs,
                              double *out)
{
    kg_butterworth_t f;
    if (kg_butterworth_init(&f, cutoff_hz, fs, KG_FILTER_RESET_GAP) != KG_OK) {
        return KG_ERR_RANGE;
    }
    if (n > 0 && out != x) {
        memmove(out, x, n * sizeof *out);
    }
    size_t start = 0;
    while (start < n) {
        if (!isfinite(out[start])) {
            start++;
            continue;
        }
        size_t stop = start;
        while (stop < n && isfinite(out[stop])) {
            stop++;
        }
        if (stop - start >= ZERO_PHASE_MIN_RUN) {
            zero_phase_run(&f, out + start, stop - start);
        }
        start = stop;
    }
    return KG_OK;
}

/* ----------------------------------------------------------------
 * Running median
 * ---------------------------------------------------------------- */
kg_status_t kg_median_init(kg_median_t *f, double *buffer, size_t window, int reset_after_gap)
{
    if (window == 0 || buffer == NULL) {
        return KG_ERR_ARGUMENT;
    }
    f->history = buffer;
    f->sorted = buffer + window;
    f->window = window;
    f->reset_after_gap = reset_after_gap;
    kg_median_reset(f);
    return KG_OK;
}

void kg_median_reset(kg_median_t *f)
{
    f->count = 0;
    f->next = 0;
    f->gap = 0;
}

double kg_median_update(kg_median_t *f, double value)
{
    if (!isfinite(value)) {
        f->gap++;
        if (f->gap >= f->reset_after_gap) {
            f->count = 0;
            f->next = 0;
        }
        return NAN;
    }
    f->gap = 0;
    f->history[f->next] = value;
    f->next = (f->next + 1) % f->window;
    if (f->count < f->window) {
        f->count++;
    }
    /* Insertion sort: the window is a handful of samples. Until the ring is
     * full its values are at 0 .. count - 1; order does not matter after. */
    for (size_t i = 0; i < f->count; i++) {
        const double v = f->history[i];
        size_t j = i;
        while (j > 0 && f->sorted[j - 1] > v) {
            f->sorted[j] = f->sorted[j - 1];
            j--;
        }
        f->sorted[j] = v;
    }
    const size_t mid = f->count / 2;
    return f->count % 2 ? f->sorted[mid] : (f->sorted[mid - 1] + f->sorted[mid]) / 2.0;
}

/* ----------------------------------------------------------------
 * Whole-degree readout
 * ---------------------------------------------------------------- */
void kg_steady_readout_init(kg_steady_readout_t *r, double threshold)
{
    r->threshold = threshold;
    r->shown = NAN;
}

double kg_steady_readout_update(kg_steady_readout_t *r, double value)
{
    if (!isfinite(value)) {
        r->shown = NAN;
    } else if (!isfinite(r->shown) || fabs(value - r->shown) >= r->threshold) {
        r->shown = rint(value); /* halves to even */
    }
    return r->shown;
}
