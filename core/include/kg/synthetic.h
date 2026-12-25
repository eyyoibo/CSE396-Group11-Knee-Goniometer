/**
 * @file synthetic.h
 * @brief Synthetic squats: the telemetry of a board that is not there.
 *
 * Used by the generator tool and by the simulator of the desktop app.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_SYNTHETIC_H
#define KG_SYNTHETIC_H

#include <stdint.h>

#include "kg/protocol.h"
#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double motion_hz;            /**< Squats per second                        */
    double min_angle_deg;        /**< Standing                                 */
    double max_angle_deg;        /**< Deepest point                            */
    double noise_deg;            /**< Standard deviation of the Gaussian noise */
    double left_right_offset_deg; /**< Right knee minus left knee              */
} kg_synthetic_config_t;

typedef struct {
    kg_synthetic_config_t config;
    uint64_t random;
} kg_synthetic_t;

/** @brief 0.5 Hz, 0 to 120 degrees, 0.3 degrees of noise, 2 degrees of offset. */
void kg_synthetic_defaults(kg_synthetic_config_t *config);

/**
 * @brief Prepares a generator; the same seed gives the same angles.
 * @return KG_OK, KG_ERR_ARGUMENT, or KG_ERR_RANGE for a negative frequency or
 *         noise, or a minimum above the maximum.
 */
kg_status_t kg_synthetic_init(kg_synthetic_t *generator, const kg_synthetic_config_t *config,
                              uint64_t seed);

/** @brief Knee angle after @p elapsed_s seconds, with noise, within 0 to 180 degrees. */
double kg_synthetic_angle(kg_synthetic_t *generator, double elapsed_s);

/** @brief Encoder count of an angle: 20000 per revolution, ties to even. */
int32_t kg_synthetic_counts(double angle_deg);

/** @brief The packet a board would send @p elapsed_s seconds after its start. */
void kg_synthetic_packet(kg_synthetic_t *generator, uint32_t seq, double elapsed_s,
                         kg_packet_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_SYNTHETIC_H */
