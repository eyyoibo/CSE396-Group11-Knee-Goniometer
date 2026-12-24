/**
 * @file landmark_filter.c
 * @brief One Euro smoothing of the pose landmarks, see landmark_filter.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/landmark_filter.h"

kg_status_t kg_landmark_smoother_init(kg_landmark_smoother_t *s, double min_cutoff_hz,
                                      double beta, double d_cutoff_hz, double reset_gap_s)
{
    for (size_t i = 0; i < KG_LANDMARK_COUNT; i++) {
        for (int k = 0; k < 3; k++) {
            const kg_status_t status = kg_one_euro_init(&s->axis[i][k], min_cutoff_hz, beta,
                                                        d_cutoff_hz, KG_ONE_EURO_HOLD);
            if (status != KG_OK) {
                return status;
            }
        }
    }
    s->reset_gap_s = reset_gap_s;
    kg_landmark_smoother_reset(s);
    return KG_OK;
}

static void reset_filters(kg_landmark_smoother_t *s)
{
    for (size_t i = 0; i < KG_LANDMARK_COUNT; i++) {
        for (int k = 0; k < 3; k++) {
            kg_one_euro_reset(&s->axis[i][k]);
        }
    }
}

void kg_landmark_smoother_reset(kg_landmark_smoother_t *s)
{
    reset_filters(s);
    s->count = 0;
    s->last_t = 0.0;
    s->started = false;
}

kg_status_t kg_landmark_smoother_update(kg_landmark_smoother_t *s, const kg_landmark_t *in,
                                        size_t n, double t, kg_landmark_t *out)
{
    if (n > KG_LANDMARK_COUNT) {
        return KG_ERR_SIZE;
    }
    if (n != s->count || (s->started && t - s->last_t > s->reset_gap_s)) {
        reset_filters(s);
    }
    s->count = n;
    s->last_t = t;
    s->started = true;
    for (size_t i = 0; i < n; i++) {
        out[i].x = kg_one_euro_update(&s->axis[i][0], in[i].x, t);
        out[i].y = kg_one_euro_update(&s->axis[i][1], in[i].y, t);
        out[i].z = kg_one_euro_update(&s->axis[i][2], in[i].z, t);
        out[i].visibility = in[i].visibility;
    }
    return KG_OK;
}
