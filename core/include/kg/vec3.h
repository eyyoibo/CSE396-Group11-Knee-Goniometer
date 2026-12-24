/**
 * @file vec3.h
 * @brief Small 3D vector and scalar helpers of the skeleton code.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_VEC3_H
#define KG_VEC3_H

#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double x;
    double y;
    double z;
} kg_vec3_t;

#define KG_DEG_PER_RAD (180.0 / 3.14159265358979323846)
#define KG_RAD_PER_DEG (3.14159265358979323846 / 180.0)

static inline kg_vec3_t kg_vec3(double x, double y, double z)
{
    kg_vec3_t v = { x, y, z };
    return v;
}

static inline kg_vec3_t kg_vec3_add(kg_vec3_t a, kg_vec3_t b)
{
    return kg_vec3(a.x + b.x, a.y + b.y, a.z + b.z);
}

static inline kg_vec3_t kg_vec3_sub(kg_vec3_t a, kg_vec3_t b)
{
    return kg_vec3(a.x - b.x, a.y - b.y, a.z - b.z);
}

static inline kg_vec3_t kg_vec3_scale(kg_vec3_t a, double k)
{
    return kg_vec3(a.x * k, a.y * k, a.z * k);
}

static inline double kg_vec3_dot(kg_vec3_t a, kg_vec3_t b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline kg_vec3_t kg_vec3_cross(kg_vec3_t a, kg_vec3_t b)
{
    return kg_vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

static inline double kg_vec3_length(kg_vec3_t a)
{
    return sqrt(kg_vec3_dot(a, a));
}

/** @p a scaled to length 1; @p fallback if it is (almost) zero or not finite. */
static inline kg_vec3_t kg_vec3_unit(kg_vec3_t a, kg_vec3_t fallback)
{
    double length = kg_vec3_length(a);

    if (!isfinite(length) || length < 1e-9) {
        return fallback;
    }
    return kg_vec3(a.x / length, a.y / length, a.z / length);
}

/** @p value limited to low .. high; NaN gives @p low. */
static inline double kg_clamp(double value, double low, double high)
{
    return value > low ? (value < high ? value : high) : low;
}

/** Angle between two unit vectors, 0 to 180 degrees. */
static inline double kg_vec3_angle_deg(kg_vec3_t a, kg_vec3_t b)
{
    return acos(kg_clamp(kg_vec3_dot(a, b), -1.0, 1.0)) * KG_DEG_PER_RAD;
}

#ifdef __cplusplus
}
#endif

#endif /* KG_VEC3_H */
