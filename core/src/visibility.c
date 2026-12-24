/**
 * @file visibility.c
 * @brief Leg selection and visibility hysteresis, see visibility.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/visibility.h"

kg_status_t kg_leg_landmark_indices(kg_side_t side, kg_leg_indices_t *out)
{
    static const kg_leg_indices_t left = { 23, 25, 27, 31 };
    static const kg_leg_indices_t right = { 24, 26, 28, 32 };

    if (side == KG_SIDE_LEFT) {
        *out = left;
    } else if (side == KG_SIDE_RIGHT) {
        *out = right;
    } else {
        return KG_ERR_ARGUMENT;
    }
    return KG_OK;
}

bool kg_all_visible(const double *visibility, size_t n, double threshold)
{
    for (size_t i = 0; i < n; i++) {
        if (!(visibility[i] >= threshold)) {
            return false;
        }
    }
    return true;
}

kg_status_t kg_visibility_gate_init(kg_visibility_gate_t *g, double enter, double exit)
{
    if (!(0.0 <= exit && exit <= enter && enter <= 1.0)) {
        return KG_ERR_RANGE;
    }
    g->enter = enter;
    g->exit = exit;
    g->valid = 0;
    return KG_OK;
}

bool kg_visibility_gate_update(kg_visibility_gate_t *g, int group, const double *visibility,
                               size_t n)
{
    if (group < 0 || group >= KG_VISIBILITY_MAX_GROUPS) {
        return false;
    }
    double lowest = n > 0 ? visibility[0] : 0.0;
    for (size_t i = 1; i < n; i++) {
        if (visibility[i] < lowest) {
            lowest = visibility[i];
        }
    }
    const uint32_t bit = UINT32_C(1) << group;
    if (lowest >= ((g->valid & bit) ? g->exit : g->enter)) {
        g->valid |= bit;
        return true;
    }
    g->valid &= ~bit;
    return false;
}

void kg_visibility_gate_reset_group(kg_visibility_gate_t *g, int group)
{
    if (group >= 0 && group < KG_VISIBILITY_MAX_GROUPS) {
        g->valid &= ~(UINT32_C(1) << group);
    }
}

void kg_visibility_gate_reset(kg_visibility_gate_t *g)
{
    g->valid = 0;
}

void kg_side_selector_init(kg_side_selector_t *s, double margin, int frames)
{
    s->margin = margin;
    s->frames = frames > 1 ? frames : 1;
    s->votes = 0;
    s->current = KG_SIDE_NONE;
}

static double mean_leg_visibility(const kg_landmark_t *lm, kg_side_t side)
{
    kg_leg_indices_t leg;
    (void)kg_leg_landmark_indices(side, &leg);
    return (lm[leg.hip].visibility + lm[leg.knee].visibility + lm[leg.ankle].visibility) / 3.0;
}

kg_side_t kg_side_selector_update(kg_side_selector_t *s,
                                const kg_landmark_t landmarks[KG_POSE_LANDMARKS])
{
    const double score[2] = { mean_leg_visibility(landmarks, KG_SIDE_LEFT),
                              mean_leg_visibility(landmarks, KG_SIDE_RIGHT) };
    const kg_side_t best = score[KG_SIDE_LEFT] >= score[KG_SIDE_RIGHT] ? KG_SIDE_LEFT
                                                                     : KG_SIDE_RIGHT;
    if (s->current == KG_SIDE_NONE) {
        s->current = best;
    } else if (best != s->current && score[best] - score[s->current] >= s->margin) {
        s->votes++;
        if (s->votes >= s->frames) {
            s->current = best;
            s->votes = 0;
        }
    } else {
        s->votes = 0;
    }
    return s->current;
}
