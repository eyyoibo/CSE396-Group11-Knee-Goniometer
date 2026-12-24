/**
 * @file test_one_euro.c
 * @brief kg/one_euro.h against both Python filters it replaces, and by hand.
 *
 * Ports the TestOneEuroFilter classes of test_landmark_filter.py (Module 3)
 * and test_body_motion.py (Module 2).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/one_euro.h"
#include "kg_test.h"

static void test_golden_one_euro(void)
{
    static kg_golden_t g;
    kg_one_euro_t filter;
    bool hold = true;

    if (!kg_golden_open(&g, "one_euro.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        double x;
        double time;
        double y;

        if (strcmp(g.field[0], "filter") == 0) {
            hold = strcmp(g.field[1], "hold") == 0;
            CHECK(kg_one_euro_init(&filter, strtod(g.field[2], NULL), strtod(g.field[3], NULL),
                                   strtod(g.field[4], NULL),
                                   hold ? KG_ONE_EURO_HOLD : KG_ONE_EURO_RESTART) == KG_OK);
            continue;
        }
        x = strtod(g.field[0], NULL);
        time = strtod(g.field[1], NULL);
        y = hold ? kg_one_euro_update(&filter, x, time) : kg_one_euro_update_dt(&filter, x, time);
        if (!CHECK_NEAR(y, strtod(g.field[2], NULL), 1e-9)) {
            printf("        one_euro.txt line %d\n", g.line);
        }
    }
}

static void test_parameters_are_validated(void)
{
    kg_one_euro_t filter;

    CHECK(kg_one_euro_init(&filter, 0.0, 2.0, 1.0, KG_ONE_EURO_HOLD) == KG_ERR_RANGE);
    CHECK(kg_one_euro_init(&filter, 1.0, -1.0, 1.0, KG_ONE_EURO_HOLD) == KG_ERR_RANGE);
    CHECK(kg_one_euro_init(&filter, 1.0, 2.0, 0.0, KG_ONE_EURO_HOLD) == KG_ERR_RANGE);
    CHECK(kg_one_euro_init(&filter, NAN, 2.0, 1.0, KG_ONE_EURO_HOLD) == KG_ERR_RANGE);
    CHECK(kg_one_euro_init(NULL, 1.0, 2.0, 1.0, KG_ONE_EURO_HOLD) == KG_ERR_ARGUMENT);
    CHECK(kg_one_euro_init(&filter, 1.0, 0.0, 1.0, KG_ONE_EURO_HOLD) == KG_OK);
}

static void test_still_input_is_smoothed_and_fast_input_followed(void)
{
    kg_one_euro_t slow;
    kg_one_euro_t fast;
    double y = 0.0;

    kg_one_euro_init(&slow, 1.6, 6.0, 1.0, KG_ONE_EURO_RESTART);
    kg_one_euro_init(&fast, 1.6, 6.0, 1.0, KG_ONE_EURO_RESTART);
    for (int k = 0; k < 30; k++) {
        kg_one_euro_update_dt(&slow, 0.0, 1.0 / 30.0);
        kg_one_euro_update_dt(&fast, 0.0, 1.0 / 30.0);
    }
    CHECK(fabs(kg_one_euro_update_dt(&slow, 0.01, 1.0 / 30.0)) < 0.01 * 0.6);
    for (int k = 0; k < 5; k++) {
        y = kg_one_euro_update_dt(&fast, 1.0, 1.0 / 30.0);
    }
    CHECK(y > 0.9);
}

static void test_result_does_not_depend_on_the_frame_rate(void)
{
    kg_one_euro_t a;
    kg_one_euro_t b;
    double ya = 0.0;
    double yb = 0.0;

    kg_one_euro_init(&a, 1.6, 6.0, 1.0, KG_ONE_EURO_RESTART);
    kg_one_euro_init(&b, 1.6, 6.0, 1.0, KG_ONE_EURO_RESTART);
    kg_one_euro_update_dt(&a, 0.0, 0.01);
    kg_one_euro_update_dt(&b, 0.0, 0.01);
    for (int k = 0; k < 30; k++) {
        ya = kg_one_euro_update_dt(&a, 0.3, 1.0 / 30.0);
    }
    for (int k = 0; k < 60; k++) {
        yb = kg_one_euro_update_dt(&b, 0.3, 1.0 / 60.0);
    }
    CHECK_NEAR(ya, yb, 0.02);
}

static void test_not_a_number_leaves_the_state_alone(void)
{
    static const kg_one_euro_no_step_t modes[] = { KG_ONE_EURO_HOLD, KG_ONE_EURO_RESTART };

    for (int m = 0; m < 2; m++) {
        kg_one_euro_t filter;

        kg_one_euro_init(&filter, 1.0, 2.0, 1.0, modes[m]);
        CHECK(isnan(kg_one_euro_update_dt(&filter, NAN, 0.03)));
        CHECK(kg_one_euro_update_dt(&filter, 1.0, 0.03) == 1.0); /* still the first sample */
        CHECK(isnan(kg_one_euro_update_dt(&filter, NAN, 0.03)));
        CHECK(kg_one_euro_update_dt(&filter, 1.0, 0.03) == 1.0);
        CHECK(isinf(kg_one_euro_update(&filter, INFINITY, 1.0)));
        CHECK(isfinite(kg_one_euro_update_dt(&filter, 2.0, 0.03)));
    }
}

static void test_no_time_step(void)
{
    kg_one_euro_t hold;
    kg_one_euro_t restart;

    kg_one_euro_init(&hold, 1.0, 2.0, 1.0, KG_ONE_EURO_HOLD);
    kg_one_euro_init(&restart, 1.0, 2.0, 1.0, KG_ONE_EURO_RESTART);
    kg_one_euro_update(&hold, 1.0, 5.0);
    kg_one_euro_update(&restart, 1.0, 5.0);
    CHECK(kg_one_euro_update(&hold, 2.0, 5.0) == 1.0);
    CHECK(kg_one_euro_update(&hold, 2.0, 4.0) == 1.0);
    CHECK(kg_one_euro_update(&restart, 2.0, 5.0) == 2.0);
    CHECK(kg_one_euro_update(&restart, 3.0, 4.0) == 3.0);
}

static void test_reset(void)
{
    kg_one_euro_t filter;

    kg_one_euro_init(&filter, 1.0, 2.0, 1.0, KG_ONE_EURO_HOLD);
    kg_one_euro_update(&filter, 1.0, 5.0);
    kg_one_euro_reset(&filter);
    CHECK(kg_one_euro_update(&filter, 7.0, 1.0) == 7.0);
}

int main(void)
{
    test_golden_one_euro();
    test_parameters_are_validated();
    test_still_input_is_smoothed_and_fast_input_followed();
    test_result_does_not_depend_on_the_frame_rate();
    test_not_a_number_leaves_the_state_alone();
    test_no_time_step();
    test_reset();
    return kg_test_result("one_euro");
}
