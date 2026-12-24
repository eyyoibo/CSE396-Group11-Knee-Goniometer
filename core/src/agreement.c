/**
 * @file agreement.c
 * @brief Encoder and camera agreement statistics (see kg/agreement.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/agreement.h"

#include <math.h>
#include <stdbool.h>

static bool is_pair(double encoder, double camera)
{
    return isfinite(encoder) && isfinite(camera);
}

/** Sum of squared deviations of the differences from their mean. */
static double squared_deviations(const double *encoder, const double *camera, size_t count,
                                 double mean)
{
    double sum = 0.0;

    for (size_t i = 0; i < count; i++) {
        if (is_pair(encoder[i], camera[i])) {
            double deviation = camera[i] - encoder[i] - mean;
            sum += deviation * deviation;
        }
    }
    return sum;
}

void kg_agreement(const double *encoder, const double *camera, size_t count, kg_agreement_t *out)
{
    double sum = 0.0;
    double sum_abs = 0.0;
    double sum_squares = 0.0;
    double n;

    *out = (kg_agreement_t){ 0, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN };
    for (size_t i = 0; i < count; i++) {
        double difference = camera[i] - encoder[i];

        if (!is_pair(encoder[i], camera[i])) {
            continue;
        }
        if (out->n == 0 || encoder[i] > out->peak_flexion) {
            out->peak_flexion = encoder[i];
            out->peak_discrepancy = difference;
        }
        out->n++;
        sum += difference;
        sum_abs += fabs(difference);
        sum_squares += difference * difference;
    }
    if (out->n == 0) {
        return;
    }
    n = (double)out->n;
    out->mae = sum_abs / n;
    out->rmse = sqrt(sum_squares / n);
    out->bias = sum / n;
    out->sd = out->n > 1
                  ? sqrt(squared_deviations(encoder, camera, count, out->bias) / (n - 1.0))
                  : 0.0;
    out->upper_loa = out->bias + 1.96 * out->sd;
    out->lower_loa = out->bias - 1.96 * out->sd;
    out->peak_abs_discrepancy = fabs(out->peak_discrepancy);
}
