/**
 * @file test_leg_analysis.c
 * @brief Tests of the angles of one frame.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"

#include "leg_analysis.h"

static const int leg_indices[8] = { 23, 24, 25, 26, 27, 28, 31, 32 };

static void test_golden(void)
{
    golden g = golden_open("leg_analysis.txt");

    while (golden_next(&g)) {
        kg_leg_tracker_t tracker;
        kg_leg_analysis_t r;
        const kg_side_t side = (kg_side_t)golden_int(&g);
        CHECK(kg_leg_tracker_init(&tracker, golden_number(&g)) == KG_OK);
        const bool smooth = golden_int(&g) != 0;
        const int frames = golden_int(&g);
        for (int i = 0; i < frames; i++) {
            kg_landmark_t raw[KG_POSE_LANDMARKS], soft[KG_POSE_LANDMARKS];
            if (golden_int(&g) == 0) {
                CHECK(!kg_leg_analyze(&tracker, NULL, NULL, 1280, 720, side, &r));
                CHECK(r.side == KG_SIDE_NONE && !r.valid && isnan(r.angle_deg));
                continue;
            }
            for (int k = 0; k < KG_POSE_LANDMARKS; k++) {
                raw[k] = (kg_landmark_t){ 0.5, 0.5, 0.0, 0.2 };
            }
            for (int k = 0; k < 8; k++) {
                kg_landmark_t *p = &raw[leg_indices[k]];
                p->x = golden_number(&g);
                p->y = golden_number(&g);
                p->visibility = golden_number(&g);
            }
            for (int k = 0; k < KG_POSE_LANDMARKS; k++) {
                soft[k] = raw[k];
                soft[k].x += 0.01;
                soft[k].y *= 0.99;
            }
            CHECK(kg_leg_analyze(&tracker, raw, smooth ? soft : NULL, 1280, 720, side, &r));
            CHECK(golden_int(&g) == (int)r.side);
            check_near(r.visibility, golden_number(&g), 1e-9, "visibility", g.line);
            CHECK(golden_int(&g) == r.valid);
            CHECK(golden_int(&g) == r.ankle_valid);
            check_near(r.angle_deg, golden_number(&g), 1e-9, "knee", g.line);
            check_near(r.ankle_deg, golden_number(&g), 1e-9, "ankle", g.line);
            check_near(r.angle_smoothed_deg, golden_number(&g), 1e-9, "knee smoothed", g.line);
            check_near(r.ankle_smoothed_deg, golden_number(&g), 1e-9, "ankle smoothed", g.line);
            for (int k = 0; k < KG_LEG_POINTS; k++) {
                check_near(r.pixels[k].x, golden_number(&g), 1e-9, "x", g.line);
                check_near(r.pixels[k].y, golden_number(&g), 1e-9, "y", g.line);
            }
        }
    }
    fclose(g.f);
}

/* Left leg: hip above the knee, ankle in front of it (90 deg), toe below the ankle. */
static void bent_left_leg(kg_landmark_t lm[KG_POSE_LANDMARKS], double visibility)
{
    for (int i = 0; i < KG_POSE_LANDMARKS; i++) {
        lm[i] = (kg_landmark_t){ 0.5, 0.5, 0.0, 0.3 };
    }
    lm[23] = (kg_landmark_t){ 0.5, 0.2, 0.0, visibility };
    lm[25] = (kg_landmark_t){ 0.5, 0.5, 0.0, visibility };
    lm[27] = (kg_landmark_t){ 0.5 + 200.0 / 1280.0, 0.5, 0.0, visibility };
    lm[31] = (kg_landmark_t){ 0.5 + 200.0 / 1280.0, 0.6, 0.0, visibility };
}

static void test_auto_side_and_angle(void)
{
    kg_landmark_t lm[KG_POSE_LANDMARKS];
    kg_leg_tracker_t tracker;
    kg_leg_analysis_t r;

    bent_left_leg(lm, 0.95);
    CHECK(kg_leg_tracker_init(&tracker, 0.6) == KG_OK);
    CHECK(kg_leg_analyze(&tracker, lm, NULL, 1280, 720, KG_SIDE_NONE, &r));
    CHECK(r.side == KG_SIDE_LEFT && r.valid && r.ankle_valid);
    CHECK_NEAR(r.angle_deg, 90.0, 0.01);
    CHECK_NEAR(r.pixels[KG_LEG_KNEE].x, 640.0, 1e-9);
    CHECK_NEAR(r.pixels[KG_LEG_KNEE].y, 360.0, 1e-9);
    CHECK_NEAR(r.landmark_visibility[KG_LEG_HIP], 0.95, 1e-9);

    kg_leg_scale(&r, 0.5);
    CHECK_NEAR(r.pixels[KG_LEG_KNEE].x, 320.0, 1e-9);

    CHECK(kg_leg_analyze(&tracker, lm, NULL, 1280, 720, KG_SIDE_RIGHT, &r));
    CHECK(r.side == KG_SIDE_RIGHT && !r.valid && isnan(r.angle_deg));
}

static void test_hidden_foot_makes_only_the_ankle_invalid(void)
{
    kg_landmark_t lm[KG_POSE_LANDMARKS];
    kg_leg_tracker_t tracker;
    kg_leg_analysis_t r;

    bent_left_leg(lm, 0.95);
    lm[31].visibility = 0.2;
    CHECK(kg_leg_tracker_init(&tracker, 0.6) == KG_OK);
    CHECK(kg_leg_analyze(&tracker, lm, NULL, 1280, 720, KG_SIDE_LEFT, &r));
    CHECK(r.valid && !r.ankle_valid && isnan(r.ankle_deg));
}

static void test_returning_person_needs_the_threshold_again(void)
{
    kg_landmark_t good[KG_POSE_LANDMARKS], weak[KG_POSE_LANDMARKS];
    kg_leg_tracker_t tracker;
    kg_leg_analysis_t r;

    bent_left_leg(good, 0.7);
    bent_left_leg(weak, 0.5);
    CHECK(kg_leg_tracker_init(&tracker, 0.6) == KG_OK);
    CHECK(kg_leg_analyze(&tracker, good, NULL, 640, 480, KG_SIDE_LEFT, &r) && r.valid);
    CHECK(kg_leg_analyze(&tracker, weak, NULL, 640, 480, KG_SIDE_LEFT, &r) && r.valid);
    CHECK(!kg_leg_analyze(&tracker, NULL, NULL, 640, 480, KG_SIDE_LEFT, &r));
    CHECK(kg_leg_analyze(&tracker, weak, NULL, 640, 480, KG_SIDE_LEFT, &r) && !r.valid);
    CHECK_NEAR(r.visibility, 0.5, 1e-9);
    CHECK(kg_leg_tracker_init(&tracker, 1.5) == KG_ERR_RANGE);
}

int main(void)
{
    test_golden();
    test_auto_side_and_angle();
    test_hidden_foot_makes_only_the_ankle_invalid();
    test_returning_person_needs_the_threshold_again();
    return kg_test_result("leg_analysis");
}
