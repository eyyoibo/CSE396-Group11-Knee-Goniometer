/**
 * @file angles.c
 * @brief Joint angles, see angles.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/angles.h"

#include <math.h>

#define KG_PI 3.14159265358979323846
#define MIN_SEGMENT_LENGTH 1e-6

kg_point2_t kg_to_pixels(double x, double y, int width, int height)
{
    kg_point2_t p = { x * width, y * height };
    return p;
}

double kg_knee_angle(kg_point2_t hip, kg_point2_t knee, kg_point2_t ankle)
{
    /* Thigh and shank vectors, both starting at the knee. */
    const double ux = hip.x - knee.x, uy = hip.y - knee.y;
    const double vx = ankle.x - knee.x, vy = ankle.y - knee.y;
    const double norm_u = sqrt(ux * ux + uy * uy);
    const double norm_v = sqrt(vx * vx + vy * vy);

    if (norm_u < MIN_SEGMENT_LENGTH || norm_v < MIN_SEGMENT_LENGTH) {
        return NAN;
    }
    double cos_alpha = (ux * vx + uy * vy) / (norm_u * norm_v);
    if (cos_alpha > 1.0) {
        cos_alpha = 1.0;
    } else if (cos_alpha < -1.0) {
        cos_alpha = -1.0;
    }
    return 180.0 - acos(cos_alpha) * (180.0 / KG_PI);
}

double kg_ankle_angle(kg_point2_t knee, kg_point2_t ankle, kg_point2_t foot)
{
    /* interior - 90 with the sign turned: (180 - interior) - 90. */
    const double flex = kg_knee_angle(knee, ankle, foot);
    return isfinite(flex) ? flex - 90.0 : NAN;
}
