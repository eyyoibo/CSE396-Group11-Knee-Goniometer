/**
 * @file synthetic.c
 * @brief Synthetic squats (see kg/synthetic.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/synthetic.h"

#include <math.h>
#include <stddef.h>

static const double PI = 3.14159265358979323846;

void kg_synthetic_defaults(kg_synthetic_config_t *config)
{
    *config = (kg_synthetic_config_t){ .motion_hz = 0.5, .max_angle_deg = 120.0,
                                       .noise_deg = 0.3, .left_right_offset_deg = 2.0 };
}

kg_status_t kg_synthetic_init(kg_synthetic_t *generator, const kg_synthetic_config_t *config,
                              uint64_t seed)
{
    if (generator == NULL || config == NULL) {
        return KG_ERR_ARGUMENT;
    }
    if (config->motion_hz < 0.0 || config->noise_deg < 0.0
        || config->min_angle_deg > config->max_angle_deg) {
        return KG_ERR_RANGE;
    }
    generator->config = *config;
    generator->random = seed;
    return KG_OK;
}

/** Uniform in (0, 1], from the splitmix64 generator. */
static double uniform(uint64_t *state)
{
    uint64_t z = *state += UINT64_C(0x9E3779B97F4A7C15);

    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    z ^= z >> 31;
    return ((double)(z >> 11) + 1.0) / 9007199254740992.0; /* 2^53 */
}

/** Standard normal value (Box-Muller). */
static double normal(uint64_t *state)
{
    const double radius = sqrt(-2.0 * log(uniform(state)));

    return radius * cos(2.0 * PI * uniform(state));
}

static double limited(double angle_deg)
{
    const double low = angle_deg > 0.0 ? angle_deg : 0.0;

    return low < 180.0 ? low : 180.0;
}

double kg_synthetic_angle(kg_synthetic_t *generator, double elapsed_s)
{
    const kg_synthetic_config_t *c = &generator->config;
    const double middle = (c->min_angle_deg + c->max_angle_deg) / 2.0;
    const double amplitude = (c->max_angle_deg - c->min_angle_deg) / 2.0;
    const double phase = 2.0 * PI * c->motion_hz * elapsed_s;

    return limited(middle + amplitude * sin(phase - PI / 2.0)
                   + c->noise_deg * normal(&generator->random));
}

int32_t kg_synthetic_counts(double angle_deg)
{
    const double count = nearbyint(angle_deg / (360.0 / COUNTS_PER_REV));

    if (count >= INT32_MAX) {
        return INT32_MAX;
    }
    return count > INT32_MIN ? (int32_t)count : INT32_MIN; /* NaN too */
}

void kg_synthetic_packet(kg_synthetic_t *generator, uint32_t seq, double elapsed_s,
                         kg_packet_t *out)
{
    const double left = kg_synthetic_angle(generator, elapsed_s);
    const double right = limited(left + generator->config.left_right_offset_deg);

    *out = (kg_packet_t){
        .seq = seq,
        .timestamp_ms = (uint32_t)(uint64_t)(elapsed_s > 0.0 ? elapsed_s * 1000.0 : 0.0),
        .left_count = kg_synthetic_counts(left),
        .right_count = kg_synthetic_counts(right),
        .left_angle = (float)left,
        .right_angle = (float)right,
    };
}
