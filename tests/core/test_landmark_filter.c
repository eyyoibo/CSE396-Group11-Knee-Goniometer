/**
 * @file test_landmark_filter.c
 * @brief Tests of kg/landmark_filter.h: smoothing, restarts and the golden data
 * of the Python reference.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"
#include "kg/landmark_filter.h"

static void init_default(kg_landmark_smoother_t *s)
{
    CHECK(kg_landmark_smoother_init(s, KG_LANDMARK_MIN_CUTOFF_HZ, KG_LANDMARK_BETA,
                                    KG_LANDMARK_D_CUTOFF_HZ, KG_LANDMARK_RESET_GAP_S) == KG_OK);
}

/** Smooths a pose whose landmarks are all at (x, 0.5, 0.1); returns landmark 25. */
static kg_landmark_t smooth(kg_landmark_smoother_t *s, double x, double t)
{
    kg_landmark_t pose[KG_LANDMARK_COUNT];
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        pose[i] = (kg_landmark_t){ x, 0.5, 0.1, 0.7 };
    }
    CHECK(kg_landmark_smoother_update(s, pose, KG_LANDMARK_COUNT, t, pose) == KG_OK);
    return pose[25];
}

static void test_smooths_positions_and_keeps_visibility(void)
{
    kg_landmark_smoother_t s;
    double low = 1.0, high = 0.0;
    init_default(&s);
    for (int i = 0; i < 120; i++) { /* +/- 0.003 from frame to frame */
        const kg_landmark_t p = smooth(&s, 0.5 + (i % 2 ? 0.003 : -0.003), i / 30.0);
        if (i >= 30) {
            low = fmin(low, p.x);
            high = fmax(high, p.x);
        }
        CHECK(p.visibility == 0.7);
        CHECK_NEAR(p.z, 0.1, 1e-12);
    }
    CHECK(high - low < 0.5 * 0.006);
}

static void test_input_is_not_changed(void)
{
    const kg_landmark_t in = { 0.5, 0.4, 0.3, 0.2 };
    kg_landmark_t out;
    kg_landmark_smoother_t s;
    init_default(&s);
    CHECK(kg_landmark_smoother_update(&s, &in, 1, 0.0, &out) == KG_OK);
    CHECK(out.x == 0.5 && out.y == 0.4 && out.z == 0.3 && out.visibility == 0.2);
    CHECK(in.x == 0.5);
}

static void test_restarts(void)
{
    kg_landmark_smoother_t s;
    init_default(&s);
    (void)smooth(&s, 0.2, 0.0);
    (void)smooth(&s, 0.2, 0.033);
    CHECK(smooth(&s, 0.8, 0.066).x < 0.8); /* still blended */
    CHECK(smooth(&s, 0.3, 1.1).x == 0.3);  /* long gap: starts again */
    kg_landmark_smoother_reset(&s);
    CHECK(smooth(&s, 0.9, 1.133).x == 0.9);

    /* Another number of landmarks is another pose. */
    kg_landmark_t few[2] = { { 0.1, 0.2, 0.3, 1.0 }, { 0.4, 0.5, 0.6, 1.0 } };
    CHECK(kg_landmark_smoother_update(&s, few, 2, 1.166, few) == KG_OK);
    CHECK(few[0].x == 0.1 && few[1].y == 0.5);
}

static void test_bad_arguments(void)
{
    kg_landmark_smoother_t s;
    kg_landmark_t many[KG_LANDMARK_COUNT + 1] = { { 0, 0, 0, 0 } };
    CHECK(kg_landmark_smoother_init(&s, 0.0, 2.0, 1.0, 0.5) == KG_ERR_RANGE);
    CHECK(kg_landmark_smoother_init(&s, 1.0, -1.0, 1.0, 0.5) == KG_ERR_RANGE);
    init_default(&s);
    CHECK(kg_landmark_smoother_update(&s, many, KG_LANDMARK_COUNT + 1, 0.0, many) ==
          KG_ERR_SIZE);
}

static void test_golden(void)
{
    golden g = golden_open("landmark_filter.txt");
    while (golden_next(&g)) {
        kg_landmark_smoother_t s;
        const int line = g.line;
        CHECK(golden_is(&g, "smooth"));
        const double min_cutoff = golden_number(&g), beta = golden_number(&g);
        const double d_cutoff = golden_number(&g), gap = golden_number(&g);
        CHECK(kg_landmark_smoother_init(&s, min_cutoff, beta, d_cutoff, gap) == KG_OK);
        for (int frames = golden_int(&g); frames > 0; frames--) {
            const double t = golden_number(&g);
            const size_t n = (size_t)golden_int(&g);
            kg_landmark_t pose[KG_LANDMARK_COUNT];
            if (n == 0) {
                continue; /* nobody in the picture */
            }
            double *in = golden_array(&g, 3 * n), *expected = golden_array(&g, 3 * n);
            for (size_t i = 0; i < n; i++) {
                pose[i] = (kg_landmark_t){ in[3 * i], in[3 * i + 1], in[3 * i + 2], 1.0 };
            }
            CHECK(kg_landmark_smoother_update(&s, pose, n, t, pose) == KG_OK);
            for (size_t i = 0; i < n; i++) {
                check_near(pose[i].x, expected[3 * i], 1e-9, "x", line);
                check_near(pose[i].y, expected[3 * i + 1], 1e-9, "y", line);
                check_near(pose[i].z, expected[3 * i + 2], 1e-9, "z", line);
            }
            free(in);
            free(expected);
        }
    }
    (void)fclose(g.f);
}

int main(void)
{
    test_smooths_positions_and_keeps_visibility();
    test_input_is_not_changed();
    test_restarts();
    test_bad_arguments();
    test_golden();
    return kg_test_result("landmark_filter");
}
