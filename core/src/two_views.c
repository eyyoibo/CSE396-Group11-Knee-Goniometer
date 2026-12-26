/**
 * @file two_views.c
 * @brief Implementation of kg/two_views.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/two_views.h"

#include <math.h>

#define LEAST_VISIBILITY 0.5
#define LEAST_WIDTH 0.05 /* of hips and shoulders together, metres */

/** From the right side of the body to the left one, seen from above; length 1. */
static bool across(const kg_landmark_t *p, double *x, double *z)
{
    double width;

    *x = p[KG_L_HIP].x - p[KG_R_HIP].x + p[KG_L_SHOULDER].x - p[KG_R_SHOULDER].x;
    *z = p[KG_L_HIP].z - p[KG_R_HIP].z + p[KG_L_SHOULDER].z - p[KG_R_SHOULDER].z;
    width = hypot(*x, *z);
    if (!isfinite(width) || width < LEAST_WIDTH) {
        return false;
    }
    *x /= width;
    *z /= width;
    return true;
}

bool kg_take_leg(kg_landmark_t first[KG_LANDMARK_COUNT],
                 const kg_landmark_t second[KG_LANDMARK_COUNT], kg_side_t side)
{
    static const int LEG[4] = { KG_L_KNEE, KG_L_ANKLE, KG_L_HEEL, KG_L_FOOT_INDEX };
    double x1, z1, x2, z2;
    double c, s;
    const kg_landmark_t *hip;

    if ((side != KG_LEFT && side != KG_RIGHT) || !across(first, &x1, &z1)
        || !across(second, &x2, &z2)) {
        return false;
    }
    hip = &second[KG_L_HIP + side];
    if (!(hip->visibility >= LEAST_VISIBILITY)) {
        return false;
    }
    for (int k = 0; k < 4; k++) {
        const kg_landmark_t *p = &second[LEG[k] + side];

        /* the heel and the toes only have to be there: shoes hide them easily */
        if (!isfinite(p->x) || !isfinite(p->y) || !isfinite(p->z)
            || (k < 2 && !(p->visibility >= LEAST_VISIBILITY))) {
            return false;
        }
    }
    /* the turn about the vertical from the second view to the first one */
    c = x1 * x2 + z1 * z2;
    s = z1 * x2 - x1 * z2;
    for (int k = 0; k < 4; k++) {
        const kg_landmark_t *p = &second[LEG[k] + side];
        const kg_landmark_t *from = &first[KG_L_HIP + side];
        const double x = p->x - hip->x;
        const double z = p->z - hip->z;
        kg_landmark_t *out = &first[LEG[k] + side];

        out->x = from->x + c * x - s * z;
        out->y = from->y + p->y - hip->y;
        out->z = from->z + s * x + c * z;
        out->visibility = p->visibility;
    }
    return true;
}
