/**
 * @file test_filters.c
 * @brief Tests of kg/filters.h: filter behaviour and the golden data of the
 * Python reference.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"
#include "kg/filters.h"

#define TOLERANCE 1e-9

static void test_design_limits(void)
{
    kg_biquad_t c;
    CHECK(kg_butterworth_design(6.0, 30.0, &c) == KG_OK);
    /* DC gain 1: (b0 + b1 + b2) / (1 + a1 + a2) */
    CHECK(kg_near((c.b0 + c.b1 + c.b2) / (1.0 + c.a1 + c.a2), 1.0, 1e-12));
    CHECK(kg_butterworth_design(0.0, 30.0, &c) == KG_ERR_RANGE);
    CHECK(kg_butterworth_design(15.0, 30.0, &c) == KG_ERR_RANGE);
    CHECK(kg_butterworth_design(-1.0, 30.0, &c) == KG_ERR_RANGE);
}

static void test_constant_input_is_unchanged(void)
{
    kg_butterworth_t f;
    CHECK(kg_butterworth_init(&f, 6.0, 30.0, KG_FILTER_RESET_GAP) == KG_OK);
    for (int i = 0; i < 50; i++) {
        CHECK(kg_near(kg_butterworth_update(&f, 42.0), 42.0, TOLERANCE));
    }
}

static void test_nan_passes_and_resets_after_the_gap(void)
{
    kg_butterworth_t f;
    CHECK(kg_butterworth_init(&f, 6.0, 30.0, 3) == KG_OK);
    (void)kg_butterworth_update(&f, 10.0);
    CHECK(isnan(kg_butterworth_update(&f, NAN)));
    CHECK(kg_butterworth_update(&f, 50.0) < 50.0); /* short gap: still filtering */
    for (int i = 0; i < 3; i++) {
        CHECK(isnan(kg_butterworth_update(&f, NAN)));
    }
    CHECK(kg_near(kg_butterworth_update(&f, 50.0), 50.0, TOLERANCE)); /* restarted */
}

static void test_rate_tracking(void)
{
    kg_butterworth_t f, g;
    CHECK(kg_butterworth_init(&f, 6.0, 30.0, KG_FILTER_RESET_GAP) == KG_OK);
    CHECK(!kg_butterworth_set_sample_rate(&f, 26.0) && f.fs == 30.0);
    CHECK(kg_butterworth_set_sample_rate(&f, 21.0) && f.fs == 21.0);
    CHECK(f.effective_cutoff_hz == 6.0);
    CHECK(!kg_butterworth_set_sample_rate(&f, NAN));
    CHECK(!kg_butterworth_set_sample_rate(&f, 0.0));

    /* After the redesign the response equals a fresh 21 FPS design. */
    CHECK(kg_butterworth_init(&g, 6.0, 21.0, KG_FILTER_RESET_GAP) == KG_OK);
    for (int i = 0; i < 60; i++) {
        const double x = 10.0 * sin(i * 0.45);
        CHECK(kg_near(kg_butterworth_update(&f, x), kg_butterworth_update(&g, x), TOLERANCE));
    }

    CHECK(kg_butterworth_init(&f, 6.0, 30.0, KG_FILTER_RESET_GAP) == KG_OK);
    CHECK(kg_butterworth_set_sample_rate(&f, 3.0) && f.fs == 8.0); /* clamped */
    CHECK(kg_near(f.effective_cutoff_hz, 3.6, 1e-12));
    CHECK(kg_butterworth_set_sample_rate(&f, 240.0) && f.fs == 60.0);
    CHECK(f.effective_cutoff_hz == 6.0); /* the requested cutoff is back */
}

static void test_zero_phase_in_place_and_short_runs(void)
{
    double x[40], separate[40];
    for (int i = 0; i < 40; i++) {
        x[i] = i == 30 ? (double)NAN : sin(i * 0.3) + (i % 3) * 0.2;
    }
    CHECK(kg_butterworth_zero_phase(x, 40, 6.0, 30.0, separate) == KG_OK);
    CHECK(isnan(separate[30]));
    CHECK(kg_butterworth_zero_phase(x, 40, 6.0, 30.0, x) == KG_OK);
    for (int i = 0; i < 40; i++) {
        CHECK(kg_near(x[i], separate[i], 0.0));
    }
    double five[] = { 0, 1, 2, 3, 4 };
    CHECK(kg_butterworth_zero_phase(five, 5, 6.0, 30.0, five) == KG_OK);
    for (int i = 0; i < 5; i++) {
        CHECK(five[i] == i);
    }
    CHECK(kg_butterworth_zero_phase(five, 5, 15.0, 30.0, five) == KG_ERR_RANGE);
}

static void test_median(void)
{
    kg_median_t f;
    double buffer[10];
    CHECK(kg_median_init(&f, buffer, 0, 5) == KG_ERR_ARGUMENT);
    CHECK(kg_median_init(&f, NULL, 5, 5) == KG_ERR_ARGUMENT);
    CHECK(kg_median_init(&f, buffer, 5, 2) == KG_OK);
    for (int i = 0; i < 5; i++) {
        CHECK(kg_median_update(&f, 10.0) == 10.0);
    }
    CHECK(kg_median_update(&f, 90.0) == 10.0); /* single-frame spike removed */
    CHECK(isnan(kg_median_update(&f, NAN)));
    CHECK(kg_median_update(&f, 10.0) == 10.0); /* history kept over one NaN */
    CHECK(isnan(kg_median_update(&f, NAN)) && isnan(kg_median_update(&f, NAN)));
    CHECK(kg_median_update(&f, 70.0) == 70.0); /* history cleared after the gap */
}

static void test_steady_readout(void)
{
    const double in[] = { 12.4, 12.6, 12.3, 12.7, 12.5, 12.9, 13.2, 13.6 };
    const double shown[] = { 12, 12, 12, 12, 12, 13, 13, 13 };
    kg_steady_readout_t r;
    kg_steady_readout_init(&r, KG_STEADY_THRESHOLD_DEG);
    for (int i = 0; i < 8; i++) {
        CHECK(kg_steady_readout_update(&r, in[i]) == shown[i]);
    }
    CHECK(isnan(kg_steady_readout_update(&r, NAN)));
    CHECK(kg_steady_readout_update(&r, 40.2) == 40.0);
}

static void golden_online(golden *g, int line)
{
    kg_butterworth_t f;
    const double cutoff = golden_number(g), fs = golden_number(g);
    const int gap = golden_int(g), n = golden_int(g);
    CHECK(kg_butterworth_init(&f, cutoff, fs, gap) == KG_OK);
    for (int i = 0; i < n; i++) {
        golden_need(g);
        if (golden_is(g, "u")) {
            const double value = golden_number(g), expected = golden_number(g);
            check_near(kg_butterworth_update(&f, value), expected, TOLERANCE, "online", line);
        } else if (golden_is(g, "r")) {
            const double rate = golden_number(g);
            const int redesigned = golden_int(g);
            CHECK(kg_butterworth_set_sample_rate(&f, rate) == (redesigned != 0));
            CHECK(kg_near(f.fs, golden_number(g), 0.0));
            CHECK(kg_near(f.effective_cutoff_hz, golden_number(g), 0.0));
        } else {
            CHECK(golden_is(g, "x"));
            kg_butterworth_reset(&f);
        }
    }
}

static void golden_zero_phase(golden *g, int line)
{
    const double cutoff = golden_number(g), fs = golden_number(g);
    const size_t n = (size_t)golden_int(g);
    double *x = golden_array(g, n), *expected = golden_array(g, n);
    CHECK(kg_butterworth_zero_phase(x, n, cutoff, fs, x) == KG_OK);
    for (size_t i = 0; i < n; i++) {
        check_near(x[i], expected[i], TOLERANCE, "zero phase", line);
    }
    free(x);
    free(expected);
}

static void test_golden(void)
{
    golden g = golden_open("filters.txt");
    while (golden_next(&g)) {
        const int line = g.line;
        if (golden_is(&g, "design")) {
            double *v = golden_array(&g, 8);
            kg_biquad_t c = { 0, 0, 0, 0, 0 };
            CHECK((kg_butterworth_design(v[0], v[1], &c) == KG_OK) == (v[2] == 0.0));
            const double got[] = { c.b0, c.b1, c.b2, c.a1, c.a2 };
            for (int i = 0; i < 5; i++) {
                check_near(got[i], v[3 + i], 1e-12, "coefficient", line);
            }
            free(v);
        } else if (golden_is(&g, "zero_phase")) {
            golden_zero_phase(&g, line);
        } else if (golden_is(&g, "online")) {
            golden_online(&g, line);
        } else if (golden_is(&g, "median")) {
            kg_median_t f;
            double buffer[16];
            const int window = golden_int(&g), gap = golden_int(&g), n = golden_int(&g);
            CHECK(window <= 8 && kg_median_init(&f, buffer, (size_t)window, gap) == KG_OK);
            for (int i = 0; i < n; i++) {
                const double value = golden_number(&g), expected = golden_number(&g);
                check_near(kg_median_update(&f, value), expected, TOLERANCE, "median", line);
            }
        } else if (golden_is(&g, "steady")) {
            kg_steady_readout_t r;
            kg_steady_readout_init(&r, golden_number(&g));
            for (int i = golden_int(&g); i > 0; i--) {
                const double value = golden_number(&g), expected = golden_number(&g);
                check_near(kg_steady_readout_update(&r, value), expected, 0.0, "readout", line);
            }
        } else {
            CHECK(!"unknown record");
            break;
        }
    }
    (void)fclose(g.f);
}

int main(void)
{
    test_design_limits();
    test_constant_input_is_unchanged();
    test_nan_passes_and_resets_after_the_gap();
    test_rate_tracking();
    test_zero_phase_in_place_and_short_runs();
    test_median();
    test_steady_readout();
    test_golden();
    return kg_test_result("filters");
}
