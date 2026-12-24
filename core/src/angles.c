/**
 * @file angles.c
 * @brief Joint angles and timestamp interpolation, see angles.h.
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

/** Index of the last timestamp at or before q; needs t[0] <= q <= t[n - 1]. */
static size_t last_at_or_before(const double *t, size_t n, double q)
{
    size_t lo = 0, hi = n; /* t[lo] <= q, and t[hi] > q or hi == n */
    while (hi - lo > 1) {
        const size_t mid = lo + (hi - lo) / 2;
        if (t[mid] <= q) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

kg_status_t kg_interpolate_angles(const double *camera_t, const double *camera_angle, size_t n,
                          const double *query_t, double *out, size_t m)
{
    for (size_t i = 1; i < n; i++) {
        if (!(camera_t[i] > camera_t[i - 1])) { /* also catches NaN */
            return KG_ERR_ARGUMENT;
        }
    }
    for (size_t k = 0; k < m; k++) {
        const double q = query_t[k];
        if (n == 0 || !(camera_t[0] <= q && q <= camera_t[n - 1])) {
            out[k] = NAN; /* outside the recording, or a NaN query */
            continue;
        }
        const size_t i = last_at_or_before(camera_t, n, q);
        if (camera_t[i] == q) {
            out[k] = camera_angle[i];
        } else {
            out[k] = camera_angle[i] + (camera_angle[i + 1] - camera_angle[i]) *
                                           (q - camera_t[i]) / (camera_t[i + 1] - camera_t[i]);
        }
    }
    return KG_OK;
}
