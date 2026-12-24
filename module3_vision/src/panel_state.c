/**
 * @file panel_state.c
 * @brief Values and geometry of the side panel, see panel_state.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "panel_state.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "tool_util.h"

#define RADIANS_PER_DEGREE (3.14159265358979323846 / 180.0)

void kg_panel_init(kg_panel_state_t *panel, double history_s)
{
    memset(panel, 0, sizeof *panel);
    panel->history_s = history_s;
    panel->angle = panel->ankle = panel->shown = panel->ankle_shown = NAN;
    panel->side = panel->leg = KG_SIDE_NONE;
    panel->direction = 1;
    kg_panel_reset_range(panel);
}

void kg_panel_free(kg_panel_state_t *panel)
{
    free(panel->history);
    panel->history = NULL;
    panel->first = panel->count = panel->capacity = 0;
}

void kg_panel_reset_range(kg_panel_state_t *panel)
{
    panel->min_angle = panel->max_angle = NAN;
}

static void add_sample(kg_panel_state_t *panel, kg_panel_sample_t sample)
{
    if (panel->first + panel->count == panel->capacity) {
        if (panel->count > 0 && panel->first >= panel->count) {
            /* at least half of the array is free at the front: move down */
            memcpy(panel->history, panel->history + panel->first,
                   panel->count * sizeof *panel->history);
        } else {
            const size_t capacity = panel->capacity ? 2 * panel->capacity : 1024;
            kg_panel_sample_t *larger = tool_alloc(capacity, sizeof *larger);
            if (panel->count > 0) {
                memcpy(larger, panel->history + panel->first, panel->count * sizeof *larger);
            }
            free(panel->history);
            panel->history = larger;
            panel->capacity = capacity;
        }
        panel->first = 0;
    }
    panel->history[panel->first + panel->count++] = sample;
}

void kg_panel_update(kg_panel_state_t *panel, const kg_panel_input_t *in)
{
    panel->angle = in->angle;
    panel->ankle = in->ankle;
    panel->shown = in->shown;
    panel->ankle_shown = in->ankle_shown;
    panel->side = in->side;
    panel->visibility = in->visibility;
    panel->fps = in->fps;
    panel->frame = in->frame;
    if (in->direction != 0) {
        panel->direction = in->direction;
    }
    if (in->side != KG_SIDE_NONE && in->side != panel->leg) {
        if (panel->leg != KG_SIDE_NONE) {
            kg_panel_reset_range(panel); /* the other knee starts its own range */
        }
        panel->leg = in->side;
    }
    add_sample(panel, (kg_panel_sample_t){ in->t, in->angle, panel->leg });
    while (panel->history[panel->first].t < in->t - panel->history_s) {
        panel->first++;
        panel->count--;
    }
    if (isfinite(in->angle)) {
        panel->last_valid_angle = in->angle;
        panel->min_angle = fmin(panel->min_angle, in->angle); /* ignores NaN */
        panel->max_angle = fmax(panel->max_angle, in->angle);
    }
}

double kg_panel_rom(const kg_panel_state_t *panel)
{
    return panel->max_angle - panel->min_angle;
}

double kg_panel_valid_ratio(const kg_panel_state_t *panel)
{
    size_t valid = 0;
    if (panel->count == 0) {
        return 0.0;
    }
    for (size_t i = 0; i < panel->count; i++) {
        valid += isfinite(panel->history[panel->first + i].angle) ? 1 : 0;
    }
    return (double)valid / (double)panel->count;
}

int kg_leg_direction(const kg_point2_t pixels[KG_LEG_POINTS])
{
    const kg_point2_t hip = pixels[KG_LEG_HIP], knee = pixels[KG_LEG_KNEE],
                      ankle = pixels[KG_LEG_ANKLE];
    const double ux = hip.x - knee.x, uy = hip.y - knee.y;
    const double vx = ankle.x - knee.x, vy = ankle.y - knee.y;
    const double cross = ux * vy - uy * vx;
    if (fabs(cross) <= 0.05 * hypot(ux, uy) * hypot(vx, vy)) {
        return 0;
    }
    return cross > 0.0 ? 1 : -1;
}

void kg_panel_leg_points(double angle_deg, kg_point2_t knee, double thigh, double shank,
                         int direction, kg_point2_t out[KG_LEG_POINTS])
{
    const double a = angle_deg * RADIANS_PER_DEGREE;
    const double sx = direction * sin(a), sy = cos(a); /* unit vector along the shank */
    const double foot = 0.3 * shank;
    const kg_point2_t ankle = { knee.x + shank * sx, knee.y + shank * sy };

    out[KG_LEG_HIP] = (kg_point2_t){ knee.x, knee.y - thigh };
    out[KG_LEG_KNEE] = knee;
    out[KG_LEG_ANKLE] = ankle;
    out[KG_LEG_FOOT] = (kg_point2_t){ ankle.x - direction * foot * sy,
                                      ankle.y + direction * foot * sx };
}
