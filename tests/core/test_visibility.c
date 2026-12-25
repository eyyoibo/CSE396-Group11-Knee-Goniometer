/**
 * @file test_visibility.c
 * @brief Tests of kg/visibility.h: leg selection, visibility hysteresis and
 * the golden data.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"

/* Every header of libkg: two that define the same name do not compile here. */
#include "kg/agreement.h"
#include "kg/angles.h"
#include "kg/body.h"
#include "kg/camera_policy.h"
#include "kg/commands.h"
#include "kg/comparison.h"
#include "kg/filters.h"
#include "kg/landmark_filter.h"
#include "kg/link_stats.h"
#include "kg/one_euro.h"
#include "kg/packet_core.h"
#include "kg/protocol.h"
#include "kg/session_csv.h"
#include "kg/status.h"
#include "kg/telemetry_packet.h"
#include "kg/vec3.h"
#include "kg/visibility.h"

static void set_legs(kg_landmark_t lm[KG_LANDMARK_COUNT], const double left[3],
                     const double right[3])
{
    kg_leg_indices_t l, r;
    memset(lm, 0, KG_LANDMARK_COUNT * sizeof *lm);
    CHECK(kg_leg_landmark_indices(KG_LEFT, &l) == KG_OK);
    CHECK(kg_leg_landmark_indices(KG_RIGHT, &r) == KG_OK);
    lm[l.hip].visibility = left[0];
    lm[l.knee].visibility = left[1];
    lm[l.ankle].visibility = left[2];
    lm[r.hip].visibility = right[0];
    lm[r.knee].visibility = right[1];
    lm[r.ankle].visibility = right[2];
}

static kg_side_t select_mean(kg_side_selector_t *s, double left, double right)
{
    const double l[] = { left, left, left }, r[] = { right, right, right };
    kg_landmark_t lm[KG_LANDMARK_COUNT];
    set_legs(lm, l, r);
    return kg_side_selector_update(s, lm);
}

static void test_landmark_indices(void)
{
    kg_leg_indices_t leg;
    CHECK(kg_leg_landmark_indices(KG_RIGHT, &leg) == KG_OK);
    CHECK(leg.hip == 24 && leg.knee == 26 && leg.ankle == 28 && leg.foot_index == 32);
    CHECK(kg_leg_landmark_indices(KG_LEFT, &leg) == KG_OK);
    CHECK(leg.hip == 23 && leg.knee == 25 && leg.ankle == 27 && leg.foot_index == 31);
    CHECK(kg_leg_landmark_indices(KG_SIDE_NONE, &leg) == KG_ERR_ARGUMENT);
}

static void test_side_switch_needs_margin_and_consecutive_frames(void)
{
    kg_side_selector_t s;
    kg_side_selector_init(&s, 0.1, 1);
    CHECK(select_mean(&s, 0.9, 0.3) == KG_LEFT);
    CHECK(select_mean(&s, 0.80, 0.85) == KG_LEFT); /* within the margin */
    CHECK(select_mean(&s, 0.3, 0.9) == KG_RIGHT);

    kg_side_selector_init(&s, 0.1, 3);
    CHECK(select_mean(&s, 0.9, 0.3) == KG_LEFT);
    CHECK(select_mean(&s, 0.3, 0.9) == KG_LEFT);
    CHECK(select_mean(&s, 0.3, 0.9) == KG_LEFT);
    CHECK(select_mean(&s, 0.9, 0.3) == KG_LEFT); /* the count starts again */
    CHECK(select_mean(&s, 0.3, 0.9) == KG_LEFT);
    CHECK(select_mean(&s, 0.3, 0.9) == KG_LEFT);
    CHECK(select_mean(&s, 0.3, 0.9) == KG_RIGHT);
}

static void test_gate_does_not_flicker(void)
{
    const double scores[] = { 0.55, 0.62, 0.58, 0.45, 0.52, 0.41, 0.39, 0.5, 0.59, 0.61 };
    const bool expected[] = { false, true, true, true, true, true, false, false, false, true };
    kg_visibility_gate_t g;
    CHECK(kg_visibility_gate_init(&g, KG_VISIBILITY_ENTER, KG_VISIBILITY_EXIT) == KG_OK);
    for (int i = 0; i < 10; i++) {
        const double leg[] = { 0.9, scores[i], 0.9 };
        CHECK(kg_visibility_gate_update(&g, 0, leg, 3) == expected[i]);
    }
}

static void test_gate_groups_and_reset(void)
{
    const double high = 0.7, between = 0.5;
    kg_visibility_gate_t g;
    CHECK(kg_visibility_gate_init(&g, 0.4, 0.6) == KG_ERR_RANGE);
    CHECK(kg_visibility_gate_init(&g, 0.6, -0.1) == KG_ERR_RANGE);
    CHECK(kg_visibility_gate_init(&g, 0.6, 0.4) == KG_OK);
    CHECK(kg_visibility_gate_update(&g, 0, &high, 1));
    CHECK(!kg_visibility_gate_update(&g, 1, &between, 1));
    CHECK(kg_visibility_gate_update(&g, 0, &between, 1)); /* still above exit */
    CHECK(!kg_visibility_gate_update(&g, 0, NULL, 0)); /* nothing seen */
    CHECK(!kg_visibility_gate_update(&g, 0, &between, 1));
    CHECK(!kg_visibility_gate_update(&g, 2, NULL, 0));
    CHECK(kg_visibility_gate_update(&g, 31, &high, 1));
    kg_visibility_gate_reset(&g);
    CHECK(!kg_visibility_gate_update(&g, 31, &between, 1));
    CHECK(!kg_visibility_gate_update(&g, 32, &high, 1)); /* no such group */
    CHECK(!kg_visibility_gate_update(&g, -1, &high, 1));
}

static void test_plain_threshold(void)
{
    const double v[] = { 0.9, 0.6 };
    CHECK(kg_all_visible(v, 2, 0.6));
    CHECK(!kg_all_visible(v, 2, 0.61));
    CHECK(kg_all_visible(v, 0, 0.6));
}

static void golden_gate(golden *g)
{
    kg_visibility_gate_t gate;
    const double enter = golden_number(g), exit_score = golden_number(g);
    const int n = golden_int(g);
    CHECK(kg_visibility_gate_init(&gate, enter, exit_score) == KG_OK);
    for (int i = 0; i < n; i++) {
        const int group = golden_int(g), count = golden_int(g);
        if (count >= 0) {
            double *scores = golden_array(g, (size_t)count);
            const bool expected = golden_int(g) != 0;
            CHECK(kg_visibility_gate_update(&gate, group, scores, (size_t)count) == expected);
            free(scores);
        } else if (group >= 0) {
            /* The Python class could forget one group; seeing nothing does the same. */
            CHECK(!kg_visibility_gate_update(&gate, group, NULL, 0));
        } else {
            kg_visibility_gate_reset(&gate);
        }
    }
}

static void golden_side(golden *g)
{
    kg_side_selector_t s;
    const double margin = golden_number(g);
    const int frames = golden_int(g), n = golden_int(g);
    kg_side_selector_init(&s, margin, frames);
    for (int i = 0; i < n; i++) {
        kg_landmark_t lm[KG_LANDMARK_COUNT];
        double *v = golden_array(g, 6);
        set_legs(lm, v, v + 3);
        CHECK((int)kg_side_selector_update(&s, lm) == golden_int(g));
        free(v);
    }
}

static void test_golden(void)
{
    golden g = golden_open("visibility.txt");
    while (golden_next(&g)) {
        if (golden_is(&g, "gate")) {
            golden_gate(&g);
        } else if (golden_is(&g, "side")) {
            golden_side(&g);
        } else {
            CHECK(!"unknown record");
            break;
        }
    }
    (void)fclose(g.f);
}

int main(void)
{
    test_landmark_indices();
    test_side_switch_needs_margin_and_consecutive_frames();
    test_gate_does_not_flicker();
    test_gate_groups_and_reset();
    test_plain_threshold();
    test_golden();
    return kg_test_result("visibility");
}
