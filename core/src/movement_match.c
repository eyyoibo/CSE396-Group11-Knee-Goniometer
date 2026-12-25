/**
 * @file movement_match.c
 * @brief Compares curves, and the body of a person with the template: is it the same
 * movement? (see kg/movement.h)
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>

#include "kg/vec3.h"
#include "movement_internal.h"

#define BAND 12 /* points, 12 % of a repetition */
#define WIDTH (2 * BAND + 1)

/* The camera's directions may differ this much for free, and are wrong from there on. */
#define FREE_TRUNK_DEG 14.0
#define FREE_LEG_DEG 16.0
#define WRONG_DEG 43.0

#define OTHER_FACTOR 0.5 /* below this it counts as another movement */
#define MIN_SEEN 0.5     /* share of the time the camera has to see the body */

double kg_compare_curves(const double *own, const double *wanted, const double *tolerance,
                         int *partner)
{
    /* cost[i][k]: wanted point i with own point i + k - BAND; a diagonal step counts twice */
    double cost[2][WIDTH];
    unsigned char from[KG_POINTS][WIDTH];
    double total;
    int i;
    int k;

    for (i = 0; i < KG_POINTS; i++) {
        double *now = cost[i % 2];
        const double *before = cost[1 - i % 2];

        for (k = 0; k < WIDTH; k++) {
            const int j = i + k - BAND;
            double here;
            double best = INFINITY;

            now[k] = INFINITY;
            from[i][k] = 0;
            if (j < 0 || j >= KG_POINTS) {
                continue;
            }
            here = fmax(0.0, fabs(own[j] - wanted[i]) - tolerance[i]);
            if (i == 0 && j == 0) {
                now[k] = 2.0 * here;
                continue;
            }
            if (i > 0) { /* the diagonal first: it wins if all cost the same */
                best = before[k] + 2.0 * here;
            }
            if (i > 0 && k + 1 < WIDTH && before[k + 1] + here < best) {
                best = before[k + 1] + here;
                from[i][k] = 1;
            }
            if (k > 0 && now[k - 1] + here < best) {
                best = now[k - 1] + here;
                from[i][k] = 2;
            }
            now[k] = best;
        }
    }
    total = cost[(KG_POINTS - 1) % 2][BAND] / (2.0 * KG_POINTS);
    if (partner != NULL) {
        i = KG_POINTS - 1;
        k = BAND;
        partner[i] = i;
        while (i > 0) {
            if (from[i][k] == 2) {
                k--;
                continue;
            }
            k += from[i][k] == 1 ? 1 : 0;
            i--;
            partner[i] = i + k - BAND;
        }
    }
    return total;
}

void kg_match_channels(const kg_side_angles_t *pose, const bool leg_seen[2],
                       double out[KG_SCORER_BODY])
{
    out[KG_TRUNK] = pose->trunk;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        out[KG_THIGH + s] = leg_seen[s] ? pose->hip[s] : NAN;
        out[KG_SHANK + s] = leg_seen[s] ? pose->hip[s] - pose->knee[s] : NAN;
    }
}

/** The differences of one direction over the repetition. */
typedef struct {
    double value[KG_POINTS];
    double sum;
    int count;
} differences_t;

static void add_difference(differences_t *list, double difference)
{
    if (isfinite(difference)) {
        list->value[list->count++] = fabs(difference);
        list->sum += difference;
    }
}

/** 80 % percentile: a short wrong bottom position counts, a few wild frames do not.
 *  NaN if less than half is known. */
static double percentile(differences_t *list, int moments)
{
    if (list->count == 0 || 2 * list->count < moments) {
        return NAN;
    }
    kg_median(list->value, list->count); /* sorts */
    return kg_curve_at(list->value, list->count, 0.8 * (list->count - 1));
}

/** 1 = fine, 0 = wrong; an unknown difference is fine. */
static double quality(double difference, double free_deg)
{
    return isnan(difference)
               ? 1.0 : kg_clamp((WRONG_DEG - difference) / (WRONG_DEG - free_deg), 0.0, 1.0);
}

/** Mean difference if the own legs are taken as they are (0) or exchanged (1). */
static double leg_difference(const double own[KG_SCORER_BODY], const double wanted[KG_SCORER_BODY],
                             int exchange, int *compared)
{
    double sum = 0.0;

    *compared = 0;
    for (int s = 0; s < 2; s++) {
        const double difference = own[KG_THIGH + (s ^ exchange)] - wanted[KG_THIGH + s];

        if (isfinite(difference)) {
            sum += fabs(difference);
            ++*compared;
        }
    }
    return *compared > 0 ? sum / *compared : INFINITY;
}

/**
 * The pose detector sometimes takes the left leg for the right one. True if the legs
 * fit better the other way round, or if only different legs were seen.
 */
static bool legs_exchanged(const kg_movement_t *movement, const double own[KG_SCORER_BODY],
                           const double wanted[KG_SCORER_BODY])
{
    int straight;
    int crossed;
    double as_is;
    double exchanged;

    if (movement->legs != KG_LEGS_BOTH) {
        return false;
    }
    as_is = leg_difference(own, wanted, 0, &straight);
    exchanged = leg_difference(own, wanted, 1, &crossed);
    return straight == 0 ? crossed > 0 : straight == 2 && exchanged < as_is;
}

static double larger(double a, double b)
{
    return fmax(a, b); /* ignores a NaN */
}

kg_match_report_t kg_match_body(const kg_movement_t *movement,
                                const double own[][KG_SCORER_BODY],
                                const double wanted[][KG_SCORER_BODY], int count, double seen,
                                kg_advice_t *advice)
{
    kg_match_report_t report = { KG_MATCH_NOT_CHECKED, 1.0, seen, NAN, { NAN, NAN },
                                 { NAN, NAN }, 0.0 };
    differences_t list[KG_SCORER_BODY];
    double trunk;
    double legs = 1.0;
    double thigh;

    *advice = (kg_advice_t){ KG_ADVICE_GOOD, 0.0 };
    if (!movement->pose_from_camera || !(seen >= MIN_SEEN)) {
        return report;
    }
    for (int c = 0; c < KG_SCORER_BODY; c++) {
        list[c].count = 0;
        list[c].sum = 0.0;
    }
    for (int i = 0; i < count; i++) {
        const int exchange = legs_exchanged(movement, own[i], wanted[i]) ? 1 : 0;

        add_difference(&list[KG_TRUNK], own[i][KG_TRUNK] - wanted[i][KG_TRUNK]);
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            if (kg_movement_measures(movement, (kg_side_t)s)) { /* the other leg is free */
                add_difference(&list[KG_THIGH + s],
                               own[i][KG_THIGH + (s ^ exchange)] - wanted[i][KG_THIGH + s]);
                add_difference(&list[KG_SHANK + s],
                               own[i][KG_SHANK + (s ^ exchange)] - wanted[i][KG_SHANK + s]);
            }
        }
    }
    report.trunk_deg = percentile(&list[KG_TRUNK], count);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        report.thigh_deg[s] = percentile(&list[KG_THIGH + s], count);
        report.shank_deg[s] = percentile(&list[KG_SHANK + s], count);
        legs = fmin(legs, quality(report.thigh_deg[s], FREE_LEG_DEG));
        legs = fmin(legs, quality(report.shank_deg[s], FREE_LEG_DEG));
    }
    thigh = larger(report.thigh_deg[KG_LEFT], report.thigh_deg[KG_RIGHT]);
    if (isnan(report.trunk_deg) || isnan(thigh)) {
        return report;
    }
    trunk = quality(report.trunk_deg, FREE_TRUNK_DEG);
    report.factor = trunk * legs;
    report.result = report.factor < OTHER_FACTOR && (legs < 0.9 || trunk <= 0.0)
                        ? KG_MATCH_OTHER : KG_MATCH_SAME;

    if (report.result == KG_MATCH_OTHER) {
        advice->kind = KG_ADVICE_OTHER_MOVEMENT;
        advice->value = larger(report.trunk_deg,
                               larger(thigh, larger(report.shank_deg[KG_LEFT],
                                                    report.shank_deg[KG_RIGHT])));
    } else if (trunk < legs) {
        advice->kind = list[KG_TRUNK].sum > 0.0 ? KG_ADVICE_TRUNK_UPRIGHT
                                                : KG_ADVICE_TRUNK_FORWARD;
        advice->value = report.trunk_deg;
    } else if (legs < 1.0) {
        advice->kind = list[KG_THIGH].sum + list[KG_THIGH + 1].sum < 0.0
                           ? KG_ADVICE_HIP_DEEPER : KG_ADVICE_FOLLOW_FIGURE;
        advice->value = thigh;
    }
    return report;
}
