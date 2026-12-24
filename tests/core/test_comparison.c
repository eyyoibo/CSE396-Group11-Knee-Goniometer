/**
 * @file test_comparison.c
 * @brief kg/comparison.h against the Python reference and by hand.
 *
 * Ports test_comparison.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/comparison.h"
#include "kg_test.h"

static kg_encoder_history_t history; /* large: not on the stack */
static kg_comparison_window_t window;
static kg_camera_pairer_t pairer;

/* ---- golden ------------------------------------------------------------- */

static kg_side_t side_of(const char *name)
{
    return strcmp(name, "left") == 0 ? KG_LEFT : KG_RIGHT;
}

static void start(const kg_golden_t *g)
{
    kg_encoder_history_init(&history);
    history.keep_s = kg_golden_number(g, 1);
    history.max_gap_s = kg_golden_number(g, 2);
    history.offset_window = strtoul(g->field[3], NULL, 10);
    kg_comparison_window_init(&window, kg_golden_number(g, 4));
    kg_camera_pairer_init(&pairer, kg_golden_number(g, 5));
}

/** Takes all pairs that are ready and compares them with the next lines. */
static void process(kg_golden_t *g)
{
    double now = kg_golden_number(g, 1);
    long expected = strtol(g->field[2], NULL, 10);
    kg_angle_pair_t pair;

    while (kg_camera_pairer_next(&pairer, &history, now, &pair)) {
        if (!CHECK(expected-- > 0) || !CHECK(kg_golden_next(g))) {
            return;
        }
        kg_comparison_window_add(&window, pair.t, pair.encoder, pair.camera);
        kg_golden_compare(g, 1, (double[]){ pair.t, pair.camera - pair.encoder }, 2);
    }
    CHECK(expected == 0);
}

static void check_window(const kg_golden_t *g)
{
    kg_agreement_t a;
    double valid = kg_comparison_window_stats(&window, &a);

    CHECK(a.n == strtoul(g->field[1], NULL, 10));
    kg_golden_compare(g, 2, (double[]){ valid, a.mae, a.rmse, a.bias }, 4);
}

static void test_golden_comparison(void)
{
    static kg_golden_t g;

    if (!kg_golden_open(&g, "comparison.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        const char *event = g.field[0];

        if (strcmp(event, "start") == 0) {
            start(&g);
        } else if (strcmp(event, "packet") == 0) {
            double t = kg_encoder_history_add(&history, kg_golden_number(&g, 1),
                                              (uint32_t)strtoull(g.field[2], NULL, 10),
                                              kg_golden_number(&g, 3), kg_golden_number(&g, 4));
            kg_golden_compare(&g, 5, &t, 1);
        } else if (strcmp(event, "value") == 0) {
            double angle = kg_encoder_history_value_at(&history, kg_golden_number(&g, 1),
                                                       side_of(g.field[2]));
            kg_golden_compare(&g, 3, &angle, 1);
        } else if (strcmp(event, "push") == 0) {
            CHECK(kg_camera_pairer_push(&pairer, kg_golden_number(&g, 1), side_of(g.field[2]),
                                        kg_golden_number(&g, 3)));
        } else if (strcmp(event, "process") == 0) {
            process(&g);
        } else if (CHECK(strcmp(event, "window") == 0)) {
            check_window(&g);
        }
    }
}

/* ---- by hand ------------------------------------------------------------ */

/** @p n packets 20 ms apart, 10 ms late, whose left angle is 10 deg/s * device time. */
static void fill(uint32_t first_ms, int n)
{
    kg_encoder_history_init(&history);
    for (int i = 0; i < n; i++) {
        double device_s = first_ms / 1000.0 + i * 0.02;

        kg_encoder_history_add(&history, 100.0 + device_s + 0.01, first_ms + (uint32_t)i * 20u,
                               10.0 * device_s, -10.0 * device_s);
    }
}

static void test_interpolation_and_range(void)
{
    fill(1000, 200);
    CHECK_NEAR(kg_encoder_history_value_at(&history, 102.02, KG_LEFT), 20.1, 1e-9);
    CHECK_NEAR(kg_encoder_history_value_at(&history, 102.01, KG_RIGHT), -20.0, 1e-9);
    CHECK(isnan(kg_encoder_history_value_at(&history, 50.0, KG_LEFT)));
    CHECK(isnan(kg_encoder_history_value_at(&history, 500.0, KG_LEFT)));
    CHECK(isnan(kg_encoder_history_value_at(&history, NAN, KG_LEFT)));
    CHECK(isnan(kg_encoder_history_value_at(&history, 102.0, KG_SIDE_NONE)));
}

static void test_no_interpolation_across_a_gap(void)
{
    kg_encoder_history_init(&history);
    CHECK(isnan(kg_encoder_history_latest(&history)));
    CHECK(isnan(kg_encoder_history_value_at(&history, 1.0, KG_LEFT)));
    kg_encoder_history_add(&history, 1.0, 1000, 0.0, 0.0);
    kg_encoder_history_add(&history, 1.5, 1500, 5.0, 5.0);
    CHECK(isnan(kg_encoder_history_value_at(&history, 1.25, KG_LEFT)));
    CHECK(kg_encoder_history_value_at(&history, 1.5, KG_LEFT) == 5.0);
}

/** After 49.7 days the 32-bit millisecond counter starts at 0 again. */
static void test_timestamp_wrap_is_not_a_restart(void)
{
    fill(UINT32_MAX - 99, 20); /* the wrap is after the fifth packet */
    CHECK(history.count == 20);
    CHECK_NEAR(kg_encoder_history_latest(&history), 100.0 + (UINT32_MAX - 99) / 1000.0 + 0.39,
               1e-6);
}

/** Up to half of the counter range forward is a pause, more is a restart. */
static void test_long_pause_is_not_a_restart(void)
{
    kg_encoder_history_init(&history);
    history.keep_s = 1e9;
    kg_encoder_history_add(&history, 0.0, 0, 1.0, 1.0);
    kg_encoder_history_add(&history, 2147483.648, UINT32_C(1) << 31, 2.0, 2.0);
    CHECK(history.count == 2);
    kg_encoder_history_add(&history, 4294967.296, 0, 3.0, 3.0);
    CHECK(history.count == 3); /* the wrap, half a range later */
    kg_encoder_history_add(&history, 4294968.0, UINT32_MAX, 4.0, 4.0); /* 1 ms back */
    CHECK(history.count == 1);
}

/** Times always increase, also for two packets with the same timestamp. */
static void test_repeated_timestamp(void)
{
    double first;

    kg_encoder_history_init(&history);
    first = kg_encoder_history_add(&history, 1.0, 1000, 10.0, 0.0);
    CHECK_NEAR(kg_encoder_history_add(&history, 1.0, 1000, 20.0, 0.0), first + 1e-6, 1e-12);
    CHECK(kg_encoder_history_value_at(&history, first, KG_LEFT) == 10.0);
    CHECK_NEAR(kg_encoder_history_value_at(&history, first + 5e-7, KG_LEFT), 15.0, 1e-3);
}

static void test_restart_clears_the_history(void)
{
    fill(1000, 20);
    kg_encoder_history_add(&history, 200.0, 5, 1.0, 1.0);
    CHECK(history.count == 1);
    CHECK(isnan(kg_encoder_history_value_at(&history, 101.2, KG_LEFT)));
    CHECK(kg_encoder_history_value_at(&history, 200.0, KG_LEFT) == 1.0);
}

/** More packets than fit within keep_s: the oldest ones make room. */
static void test_full_history_keeps_the_newest(void)
{
    kg_encoder_history_init(&history);
    for (uint32_t i = 0; i < KG_HISTORY_CAPACITY + 500; i++) {
        kg_encoder_history_add(&history, i / 1000.0, i, i, 0.0);
    }
    CHECK(history.count == KG_HISTORY_CAPACITY);
    CHECK_NEAR(kg_encoder_history_value_at(&history, 4.5, KG_LEFT), 4500.0, 1e-6);
    CHECK_NEAR(kg_encoder_history_value_at(&history, 0.5005, KG_LEFT), 500.5, 1e-6);
    CHECK(isnan(kg_encoder_history_value_at(&history, 0.4, KG_LEFT)));
}

static void test_sample_waits_for_the_encoder(void)
{
    kg_angle_pair_t pair;

    kg_encoder_history_init(&history);
    kg_camera_pairer_init(&pairer, 0.5);
    kg_encoder_history_add(&history, 10.000, 1000, 10.0, 0.0);
    kg_encoder_history_add(&history, 10.020, 1020, 12.0, 0.0);
    CHECK(kg_camera_pairer_push(&pairer, 10.030, KG_LEFT, 14.5));
    CHECK(!kg_camera_pairer_next(&pairer, &history, 10.031, &pair));
    kg_encoder_history_add(&history, 10.040, 1040, 14.0, 0.0);
    CHECK(kg_camera_pairer_next(&pairer, &history, 10.041, &pair));
    CHECK(pair.side == KG_LEFT && pair.t == 10.030);
    CHECK_NEAR(pair.camera - pair.encoder, 1.5, 1e-9);
    CHECK(!kg_camera_pairer_next(&pairer, &history, 99.0, &pair));
}

static void test_sample_gives_up_after_the_longest_wait(void)
{
    kg_angle_pair_t pair;

    kg_encoder_history_init(&history);
    kg_camera_pairer_init(&pairer, 0.2);
    CHECK(kg_camera_pairer_push(&pairer, 5.0, KG_RIGHT, 30.0));
    CHECK(!kg_camera_pairer_next(&pairer, &history, 5.1, &pair));
    CHECK(kg_camera_pairer_next(&pairer, &history, 5.3, &pair));
    CHECK(isnan(pair.encoder) && pair.camera == 30.0);
}

static void test_pairer_refuses_no_leg_and_a_full_queue(void)
{
    kg_camera_pairer_init(&pairer, 0.5);
    CHECK(!kg_camera_pairer_push(&pairer, 1.0, KG_SIDE_NONE, 10.0));
    for (int i = 0; i < KG_PAIRER_CAPACITY; i++) {
        CHECK(kg_camera_pairer_push(&pairer, i, KG_LEFT, 10.0));
    }
    CHECK(!kg_camera_pairer_push(&pairer, 1.0, KG_LEFT, 10.0));
}

static void test_window(void)
{
    const double encoder[] = { 10.0, 20.0, 30.0, 40.0 };
    const double camera[] = { 12.0, 18.0, 33.0, NAN };
    kg_agreement_t a;

    kg_comparison_window_init(&window, 1.0);
    CHECK(kg_comparison_window_stats(&window, &a) == 0.0);
    CHECK(a.n == 0 && isnan(a.mae));
    for (int i = 0; i < 4; i++) {
        kg_comparison_window_add(&window, i * 0.1, encoder[i], camera[i]);
    }
    CHECK(kg_comparison_window_stats(&window, &a) == 0.75);
    CHECK(a.n == 3);
    CHECK_NEAR(a.mae, 7.0 / 3.0, 1e-12);
    CHECK_NEAR(a.rmse, sqrt(17.0 / 3.0), 1e-12);
    CHECK_NEAR(a.bias, 1.0, 1e-12);
    kg_comparison_window_add(&window, 2.0, 0.0, 1.0);
    CHECK(kg_comparison_window_stats(&window, &a) == 1.0);
    CHECK(a.n == 1 && a.mae == 1.0);
}

/** Far more samples than fit, first slowly (the window slides), then all at once. */
static void test_full_window_keeps_the_newest(void)
{
    kg_agreement_t a;

    kg_comparison_window_init(&window, 1.0);
    for (int i = 0; i < 3 * KG_WINDOW_CAPACITY; i++) {
        kg_comparison_window_add(&window, i * 0.01, 0.0, i);
    }
    kg_comparison_window_stats(&window, &a);
    CHECK(a.n == 100 || a.n == 101); /* 1 s at 100 Hz */
    CHECK_NEAR(a.bias, 3 * KG_WINDOW_CAPACITY - 1 - (a.n - 1) / 2.0, 1e-9);
    for (int i = 0; i < 2 * KG_WINDOW_CAPACITY; i++) {
        kg_comparison_window_add(&window, 1000.0, 0.0, i);
    }
    kg_comparison_window_stats(&window, &a);
    CHECK(a.n == KG_WINDOW_CAPACITY);
    CHECK_NEAR(a.bias, 2 * KG_WINDOW_CAPACITY - 1 - (KG_WINDOW_CAPACITY - 1) / 2.0, 1e-9);
}

int main(void)
{
    test_golden_comparison();
    test_interpolation_and_range();
    test_no_interpolation_across_a_gap();
    test_timestamp_wrap_is_not_a_restart();
    test_long_pause_is_not_a_restart();
    test_repeated_timestamp();
    test_restart_clears_the_history();
    test_full_history_keeps_the_newest();
    test_sample_waits_for_the_encoder();
    test_sample_gives_up_after_the_longest_wait();
    test_pairer_refuses_no_leg_and_a_full_queue();
    test_window();
    test_full_window_keeps_the_newest();
    return kg_test_result("comparison");
}
