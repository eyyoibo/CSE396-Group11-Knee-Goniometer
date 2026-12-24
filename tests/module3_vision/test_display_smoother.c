/**
 * @file test_display_smoother.c
 * @brief Tests of the displayed angle's smoothing and the rate meters.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"

#include "display_smoother.h"

static void test_golden(void)
{
    golden g = golden_open("display.txt");
    double buffer[10];

    while (golden_next(&g)) {
        const bool clockless = golden_is(&g, "clockless");
        kg_display_smoother_t s;
        kg_rate_meter_t meter = { 0 };
        kg_smoothing_t settings = { 0 };
        settings.cutoff_hz = golden_number(&g);
        const double fs = golden_number(&g);
        settings.median_window = (size_t)golden_int(&g);
        if (!clockless) {
            settings.angle_min_cutoff_hz = golden_number(&g);
            settings.angle_beta = golden_number(&g);
        } else if (settings.cutoff_hz == 0.0) {
            settings.angle_min_cutoff_hz = 0.2;
            settings.angle_beta = 0.05;
        }
        CHECK(kg_display_smoother_init(&s, &settings, fs, buffer) == KG_OK);
        const int n = golden_int(&g);
        for (int i = 0; i < n; i++) {
            double t = NAN;
            if (!clockless) {
                t = golden_number(&g);
            }
            const double value = golden_number(&g);
            if (!clockless) {
                const double rate = kg_rate_meter_tick(&meter, t);
                check_near(rate, golden_number(&g), 1e-9, "rate", g.line);
                CHECK(kg_rate_meter_ready(&meter) == golden_int(&g));
                const bool changed = kg_rate_meter_ready(&meter)
                                     && kg_display_smoother_set_rate(&s, rate);
                CHECK(changed == golden_int(&g));
            }
            check_near(kg_display_smoother_update(&s, value, t), golden_number(&g), 1e-9,
                       "smoothed", g.line);
        }
    }
    fclose(g.f);
}

static void test_single_frame_spike_is_removed(void)
{
    const kg_smoothing_t settings = { 3.0, 5, 0.0, 0.0 };
    kg_display_smoother_t s;
    double buffer[10];

    CHECK(kg_display_smoother_init(&s, &settings, 30.0, buffer) == KG_OK);
    for (int i = 0; i < 41; i++) {
        CHECK_NEAR(kg_display_smoother_update(&s, i == 20 ? 100.0 : 45.0, NAN), 45.0, 1e-6);
    }
}

static void test_gap_restarts_the_angle_filter(void)
{
    const kg_smoothing_t settings = { 0.0, 1, 0.2, 0.05 };
    kg_display_smoother_t s;

    CHECK(kg_display_smoother_init(&s, &settings, 30.0, NULL) == KG_OK);
    for (int i = 0; i < 30; i++) {
        (void)kg_display_smoother_update(&s, 10.0, i / 30.0);
    }
    CHECK(isnan(kg_display_smoother_update(&s, NAN, 1.0)));
    CHECK(kg_display_smoother_update(&s, 80.0, 2.0) == 80.0); /* no blending with 10 */
}

/* A movement of 60 deg/s is followed within a few degrees. */
static void test_movement_is_followed(void)
{
    const kg_smoothing_t settings = { 0.0, 1, 0.2, 0.05 };
    kg_display_smoother_t s;
    double shown = 0.0;

    CHECK(kg_display_smoother_init(&s, &settings, 30.0, NULL) == KG_OK);
    for (int i = 0; i < 60; i++) {
        (void)kg_display_smoother_update(&s, 5.0, i / 30.0);
    }
    for (int i = 0; i < 60; i++) {
        shown = kg_display_smoother_update(&s, 5.0 + 2.0 * i, 2.0 + i / 30.0);
        CHECK(i < 15 || fabs(shown - (5.0 + 2.0 * i)) < 8.0);
    }
    CHECK(fabs(shown - 123.0) < 6.0);
}

static void test_bad_settings(void)
{
    const kg_smoothing_t median = { 0.0, 5, 0.0, 0.0 }, beta = { 0.0, 1, 0.2, -1.0 };
    kg_display_smoother_t s;

    CHECK(kg_display_smoother_init(&s, &median, 30.0, NULL) == KG_ERR_ARGUMENT);
    CHECK(kg_display_smoother_init(&s, &beta, 30.0, NULL) == KG_ERR_RANGE);
}

static void test_rate_meter(void)
{
    kg_rate_meter_t meter = { 0 };

    CHECK(kg_rate_meter_rate(&meter) == 0.0);
    CHECK(kg_rate_meter_tick(&meter, 1.0) == 0.0);
    CHECK(kg_rate_meter_tick(&meter, 1.0) == 0.0); /* no time has passed */
    for (int i = 1; i <= 40; i++) {
        (void)kg_rate_meter_tick(&meter, 1.0 + i / 30.0);
    }
    CHECK(kg_rate_meter_ready(&meter));
    CHECK_NEAR(kg_rate_meter_rate(&meter), 30.0, 1e-9);
}

int main(void)
{
    test_golden();
    test_single_frame_spike_is_removed();
    test_gap_restarts_the_angle_filter();
    test_movement_is_followed();
    test_bad_settings();
    test_rate_meter();
    return kg_test_result("display_smoother");
}
