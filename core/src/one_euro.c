/**
 * @file one_euro.c
 * @brief One Euro filter (see kg/one_euro.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/one_euro.h"

#include <math.h>
#include <stddef.h>

static const double PI = 3.14159265358979323846;

double kg_low_pass_alpha(double cutoff_hz, double dt)
{
    double tau = 1.0 / (2.0 * PI * cutoff_hz);

    return 1.0 / (1.0 + tau / dt);
}

kg_status_t kg_one_euro_init(kg_one_euro_t *filter, double min_cutoff_hz, double beta,
                             double d_cutoff_hz, kg_one_euro_no_step_t no_step)
{
    if (filter == NULL) {
        return KG_ERR_ARGUMENT;
    }
    if (!(min_cutoff_hz > 0.0) || !(d_cutoff_hz > 0.0) || !(beta >= 0.0)) {
        return KG_ERR_RANGE;
    }
    filter->min_cutoff_hz = min_cutoff_hz;
    filter->beta = beta;
    filter->d_cutoff_hz = d_cutoff_hz;
    filter->no_step = no_step;
    kg_one_euro_reset(filter);
    return KG_OK;
}

void kg_one_euro_reset(kg_one_euro_t *filter)
{
    filter->primed = false;
    filter->x = 0.0;
    filter->dx = 0.0;
    filter->t = 0.0;
}

double kg_one_euro_update_dt(kg_one_euro_t *filter, double x, double dt)
{
    double speed;
    double cutoff;

    if (!isfinite(x)) {
        return x;
    }
    if (!filter->primed || (!(dt > 0.0) && filter->no_step == KG_ONE_EURO_RESTART)) {
        filter->primed = true;
        filter->x = x;
        filter->dx = 0.0;
        return x;
    }
    if (!(dt > 0.0)) {
        return filter->x;
    }
    speed = (x - filter->x) / dt;
    filter->dx += kg_low_pass_alpha(filter->d_cutoff_hz, dt) * (speed - filter->dx);
    cutoff = filter->min_cutoff_hz + filter->beta * fabs(filter->dx);
    filter->x += kg_low_pass_alpha(cutoff, dt) * (x - filter->x);
    return filter->x;
}

double kg_one_euro_update(kg_one_euro_t *filter, double x, double t)
{
    double dt = t - filter->t;
    double result;

    if (!isfinite(x)) {
        return x;
    }
    if (!filter->primed || dt > 0.0 || filter->no_step == KG_ONE_EURO_RESTART) {
        result = kg_one_euro_update_dt(filter, x, dt);
        filter->t = t;
        return result;
    }
    return filter->x;
}
