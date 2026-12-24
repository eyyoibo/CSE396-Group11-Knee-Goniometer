/**
 * @file test_agreement.c
 * @brief kg/agreement.h against the Python reference and by hand.
 *
 * Ports test_analysis_engine.py and test_analysis_engine_infinity.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/agreement.h"
#include "kg_test.h"

#define MAX_PAIRS 1000

static void test_golden_agreement(void)
{
    static kg_golden_t g;
    static double encoder[MAX_PAIRS];
    static double camera[MAX_PAIRS];
    size_t count = 0;

    if (!kg_golden_open(&g, "agreement.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        kg_agreement_t a;

        if (strcmp(g.field[0], "pair") == 0 && CHECK(count < MAX_PAIRS)) {
            encoder[count] = kg_golden_number(&g, 1);
            camera[count++] = kg_golden_number(&g, 2);
            continue;
        }
        kg_agreement(encoder, camera, count, &a);
        CHECK(a.n == strtoul(g.field[1], NULL, 10));
        kg_golden_compare(&g, 2,
                          (double[]){ a.mae, a.rmse, a.bias, a.sd, a.upper_loa, a.lower_loa,
                                      a.peak_flexion, a.peak_discrepancy,
                                      a.peak_abs_discrepancy },
                          9);
        count = 0;
    }
}

static void test_known_values(void)
{
    const double encoder[] = { 0.0, 0.0, 0.0 };
    const double camera[] = { 2.0, 3.0, 4.0 };
    kg_agreement_t a;

    kg_agreement(encoder, camera, 3, &a);
    CHECK(a.n == 3);
    CHECK_NEAR(a.mae, 3.0, 1e-12);
    CHECK_NEAR(a.rmse, sqrt(29.0 / 3.0), 1e-12);
    CHECK_NEAR(a.bias, 3.0, 1e-12);
    CHECK_NEAR(a.sd, 1.0, 1e-12);
    CHECK_NEAR(a.upper_loa, 4.96, 1e-12);
    CHECK_NEAR(a.lower_loa, 1.04, 1e-12);

    kg_agreement(camera, camera, 3, &a);
    CHECK(a.mae == 0.0 && a.rmse == 0.0 && a.sd == 0.0);
}

/** The peak is where the encoder, not the camera, reads its maximum. */
static void test_peak_follows_the_encoder(void)
{
    const double encoder[] = { 30.0, 100.0, 130.0 };
    const double camera[] = { 120.0, 95.0, NAN };
    kg_agreement_t a;

    kg_agreement(encoder, camera, 3, &a);
    CHECK(a.peak_flexion == 100.0);
    CHECK(a.peak_discrepancy == -5.0);
    CHECK(a.peak_abs_discrepancy == 5.0);
}

static void test_missing_values_are_left_out(void)
{
    const double encoder[] = { 10.0, 20.0, 30.0, INFINITY, NAN };
    const double camera[] = { 12.0, -INFINITY, 34.0, 1.0, 1.0 };
    kg_agreement_t a;

    kg_agreement(encoder, camera, 5, &a);
    CHECK(a.n == 2);
    CHECK_NEAR(a.mae, 3.0, 1e-12);
    CHECK_NEAR(a.sd, sqrt(2.0), 1e-12);
    kg_agreement(encoder + 3, camera + 3, 2, &a);
    CHECK(a.n == 0 && isnan(a.mae) && isnan(a.bias) && isnan(a.sd) && isnan(a.peak_flexion));
    kg_agreement(NULL, NULL, 0, &a);
    CHECK(a.n == 0 && isnan(a.rmse));
}

int main(void)
{
    test_golden_agreement();
    test_known_values();
    test_peak_follows_the_encoder();
    test_missing_values_are_left_out();
    return kg_test_result("agreement");
}
