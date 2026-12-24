/**
 * @file agreement.h
 * @brief How well the camera angle agrees with the encoder angle.
 *
 * With d_i = camera_i - encoder_i over the n pairs in which both are finite:
 *
 *   MAE  = mean |d_i|             RMSE = sqrt(mean d_i^2)
 *   bias = mean d_i               SD   = sample SD of d_i (n - 1), 0 for n = 1
 *   95 % limits of agreement      = bias +/- 1.96 SD        (Bland-Altman)
 *   peak discrepancy              = d_i where the encoder reads its maximum
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_AGREEMENT_H
#define KG_AGREEMENT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** All angles in degrees; NaN when there is no valid pair (n = 0). */
typedef struct {
    size_t n; /**< Valid pairs */
    double mae;
    double rmse;
    double bias;
    double sd;
    double upper_loa;
    double lower_loa;
    double peak_flexion;         /**< Largest encoder angle of a valid pair */
    double peak_discrepancy;     /**< Camera - encoder at that angle        */
    double peak_abs_discrepancy;
} kg_agreement_t;

/** @brief Statistics of @p count pairs; NaN and infinity mark a missing value. */
void kg_agreement(const double *encoder, const double *camera, size_t count, kg_agreement_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_AGREEMENT_H */
