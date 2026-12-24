/**
 * @file test_retarget.c
 * @brief kg/retarget.h against the Python reference and by hand.
 *
 * Ports test_pose_retarget.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/retarget.h"
#include "kg_test.h"

#define ASPECT (16.0 / 9.0)

static const int BOTH_LEGS[] = { KG_L_HIP, KG_L_KNEE, KG_L_ANKLE, KG_R_HIP, KG_R_KNEE, KG_R_ANKLE };

/* ---- golden ------------------------------------------------------------- */

static void compare_pose(kg_golden_t *g, const char *name, const kg_pose_t *pose)
{
    if (CHECK(kg_golden_next(g)) && CHECK(strcmp(g->field[0], name) == 0)) {
        kg_golden_compare(g, 1, &pose->up.x, 13 * 3);
    }
}

static void check_synthetic(kg_golden_t *g)
{
    const double knee[2] = { kg_golden_number(g, 1), kg_golden_number(g, 2) };
    const double ankle[2] = { 0.0, 0.0 };
    kg_pose_t pose = kg_encoder_pose(knee, ankle, false);
    kg_landmark_t lm[KG_LANDMARK_COUNT];

    kg_synthetic_landmarks(&pose, kg_golden_number(g, 3), kg_golden_number(g, 4), lm);
    for (int i = 0; i < KG_LANDMARK_COUNT && CHECK(kg_golden_next(g)); i++) {
        kg_golden_compare(g, 0, (double[]){ lm[i].x, lm[i].y, lm[i].z, lm[i].visibility }, 4);
    }
}

static void check_frame(kg_golden_t *g, kg_pose_tracker_t *tracker)
{
    const double now = kg_golden_number(g, 1);
    const double aspect = kg_golden_number(g, 2);
    kg_landmark_t lm[KG_LANDMARK_COUNT];
    kg_pose_t pose;

    for (int i = 0; i < KG_LANDMARK_COUNT && CHECK(kg_golden_next(g)); i++) {
        lm[i] = (kg_landmark_t){ kg_golden_number(g, 0), kg_golden_number(g, 1),
                                 kg_golden_number(g, 2), kg_golden_number(g, 3) };
    }
    CHECK(kg_golden_next(g));
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        CHECK(kg_leg_out_of_frame(lm, (kg_side_t)s) == (g->field[1 + s][0] == '1'));
        CHECK(kg_leg_is_seen(lm, (kg_side_t)s) == (g->field[3 + s][0] == '1'));
    }
    pose = kg_pose_from_landmarks(lm, aspect, NULL, 1.0);
    compare_pose(g, "single", &pose);
    kg_pose_tracker_update(tracker, lm, aspect, now);
    compare_pose(g, "tracked", &tracker->pose);
}

static void test_golden_retarget(void)
{
    static kg_golden_t g;
    kg_pose_tracker_t tracker;

    if (!kg_golden_open(&g, "retarget.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        if (strcmp(g.field[0], "synthetic") == 0) {
            check_synthetic(&g);
        } else if (strcmp(g.field[0], "tracker") == 0) {
            kg_pose_tracker_init(&tracker, kg_golden_number(&g, 1), kg_golden_number(&g, 2));
        } else if (CHECK(strcmp(g.field[0], "frame") == 0)) {
            check_frame(&g, &tracker);
        }
    }
}

/* ---- by hand ------------------------------------------------------------ */

static void person(kg_landmark_t *lm, double left, double right, double facing)
{
    const double knee[2] = { left, right };
    const double ankle[2] = { 0.0, 0.0 };
    kg_pose_t pose = kg_encoder_pose(knee, ankle, false);

    kg_synthetic_landmarks(&pose, ASPECT, facing, lm);
}

static void test_knees_survive_the_trip_through_the_camera(void)
{
    static const double cases[][3] = { { 0.0, 0.0, 1.0 }, { 40.0, 20.0, 1.0 },
                                       { 95.0, 120.0, 1.0 }, { 70.0, 10.0, -1.0 } };
    kg_landmark_t lm[KG_LANDMARK_COUNT];

    for (int i = 0; i < 4; i++) {
        kg_pose_t pose;

        person(lm, cases[i][0], cases[i][1], cases[i][2]);
        pose = kg_pose_from_landmarks(lm, ASPECT, NULL, 1.0);
        CHECK_NEAR(kg_pose_knee_flexion_deg(&pose, KG_LEFT), cases[i][0], 1e-5);
        CHECK_NEAR(kg_pose_knee_flexion_deg(&pose, KG_RIGHT), cases[i][1], 1e-5);
        CHECK((pose.nose.x > 0.0) == (cases[i][2] > 0.0)); /* looks where the person looks */
    }
}

static void test_hidden_knee_keeps_the_previous_direction(void)
{
    const double bent[2] = { 80.0, 0.0 };
    const double flat[2] = { 0.0, 0.0 };
    const kg_pose_t previous = kg_encoder_pose(bent, flat, false);
    kg_landmark_t lm[KG_LANDMARK_COUNT];
    kg_pose_t pose;

    person(lm, 0.0, 0.0, 1.0);
    lm[KG_L_KNEE].visibility = 0.0;
    pose = kg_pose_from_landmarks(lm, ASPECT, &previous, 1.0);
    CHECK_NEAR(kg_pose_knee_flexion_deg(&pose, KG_LEFT), 80.0, 1e-9);
    CHECK_NEAR(kg_pose_knee_flexion_deg(&pose, KG_RIGHT), 0.0, 1e-5);
}

static void test_landmarks_without_a_position_change_nothing(void)
{
    const kg_pose_t standing = kg_standing_pose();
    kg_landmark_t lm[KG_LANDMARK_COUNT];
    kg_pose_t pose;

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        lm[i] = (kg_landmark_t){ NAN, NAN, NAN, 0.95 };
    }
    pose = kg_pose_from_landmarks(lm, ASPECT, NULL, 1.0);
    CHECK(memcmp(&pose, &standing, sizeof(pose)) == 0);
}

static void test_trunk_outside_the_frame_keeps_its_direction(void)
{
    kg_pose_t leaning = kg_standing_pose();
    kg_landmark_t lm[KG_LANDMARK_COUNT];
    kg_pose_t pose;

    leaning.up = kg_vec3(0.6, -0.8, 0.0);
    person(lm, 0.0, 0.0, 1.0);
    lm[KG_L_HIP].y = 1.3;
    pose = kg_pose_from_landmarks(lm, ASPECT, &leaning, 1.0);
    CHECK(fabs(pose.up.x - 0.6) > 0.1); /* one hip is enough */
    lm[KG_R_HIP].y = 1.3;
    pose = kg_pose_from_landmarks(lm, ASPECT, &leaning, 1.0);
    CHECK(pose.up.x == 0.6 && pose.up.y == -0.8);
}

static void test_depth_gain(void)
{
    kg_landmark_t lm[KG_LANDMARK_COUNT];

    person(lm, 0.0, 0.0, 1.0);
    lm[KG_L_KNEE].z -= 0.05; /* the knee is nearer to the camera than the hip */
    CHECK_NEAR(kg_pose_from_landmarks(lm, ASPECT, NULL, 0.0).thigh[KG_LEFT].z, 0.0, 1e-9);
    CHECK(kg_pose_from_landmarks(lm, ASPECT, NULL, 0.5).thigh[KG_LEFT].z > 0.0);
    CHECK(kg_pose_from_landmarks(lm, ASPECT, NULL, 0.5).thigh[KG_LEFT].z
          < kg_pose_from_landmarks(lm, ASPECT, NULL, 1.0).thigh[KG_LEFT].z);
}

/** Held for a second, then back to standing without a jump, then followed at once. */
static void test_leg_out_of_the_frame_eases_back(void)
{
    kg_pose_tracker_t tracker;
    kg_landmark_t seen[KG_LANDMARK_COUNT];
    kg_landmark_t lost[KG_LANDMARK_COUNT];
    double last = 80.0;
    bool passed_the_middle = false;

    person(seen, 80.0, 80.0, 1.0);
    memcpy(lost, seen, sizeof(seen));
    for (int i = 0; i < 3; i++) {
        lost[BOTH_LEGS[i]].y = 1.3; /* the left leg only */
    }
    kg_pose_tracker_init(&tracker, 1.0, 1.0);
    kg_pose_tracker_update(&tracker, seen, ASPECT, 0.0);
    for (int step = 1; step <= 31; step++) {
        double angle;

        kg_pose_tracker_update(&tracker, lost, ASPECT, step * 0.1);
        angle = kg_pose_knee_flexion_deg(&tracker.pose, KG_LEFT);
        CHECK(angle <= last + 1e-6);
        CHECK(step > 10 || fabs(angle - 80.0) < 1e-5);
        passed_the_middle = passed_the_middle || (angle > 5.0 && angle < 75.0);
        last = angle;
    }
    CHECK(passed_the_middle && last < 1.5);
    kg_pose_tracker_update(&tracker, lost, ASPECT, 2.0); /* the clock goes backwards */
    CHECK_NEAR(kg_pose_knee_flexion_deg(&tracker.pose, KG_LEFT), last, 1e-6);
    CHECK_NEAR(kg_pose_knee_flexion_deg(&tracker.pose, KG_RIGHT), 80.0, 1e-5);
    kg_pose_tracker_update(&tracker, seen, ASPECT, 3.2);
    CHECK_NEAR(kg_pose_knee_flexion_deg(&tracker.pose, KG_LEFT), 80.0, 1e-5);

    kg_pose_tracker_update(&tracker, lost, ASPECT, 3.3);
    CHECK(tracker.lost[KG_LEFT]);
    kg_pose_tracker_reset(&tracker);
    CHECK(!tracker.lost[KG_LEFT] && !tracker.primed);
}

/** A squatting person whose hips are behind the knees does not stand up. */
static void test_hidden_leg_inside_the_frame_stays(void)
{
    kg_pose_tracker_t tracker;
    kg_landmark_t lm[KG_LANDMARK_COUNT];

    person(lm, 80.0, 80.0, 1.0);
    kg_pose_tracker_init(&tracker, 1.0, 1.0);
    kg_pose_tracker_update(&tracker, lm, ASPECT, 0.0);
    for (int i = 0; i < 6; i++) {
        lm[BOTH_LEGS[i]].visibility = 0.1;
    }
    for (int step = 1; step < 100; step++) {
        kg_pose_tracker_update(&tracker, lm, ASPECT, step * 0.1);
    }
    CHECK_NEAR(kg_pose_knee_flexion_deg(&tracker.pose, KG_LEFT), 80.0, 1e-5);
}

static void test_smoothing(void)
{
    const double bent[2] = { 90.0, 90.0 };
    const double flat[2] = { 0.0, 0.0 };
    const kg_pose_t a = kg_standing_pose();
    const kg_pose_t b = kg_encoder_pose(bent, flat, false);
    kg_pose_t half = kg_blend_poses(&a, &b, 0.5);
    kg_pose_t none = kg_blend_poses(&a, &b, 0.0);
    kg_pose_t all = kg_blend_poses(&a, &b, 1.0);

    CHECK_NEAR(kg_pose_knee_flexion_deg(&none, KG_LEFT), 0.0, 1e-5);
    CHECK_NEAR(kg_pose_knee_flexion_deg(&half, KG_LEFT), 45.0, 1e-9);
    CHECK_NEAR(kg_pose_knee_flexion_deg(&all, KG_LEFT), 90.0, 1e-9);
}

int main(void)
{
    test_golden_retarget();
    test_knees_survive_the_trip_through_the_camera();
    test_hidden_knee_keeps_the_previous_direction();
    test_landmarks_without_a_position_change_nothing();
    test_trunk_outside_the_frame_keeps_its_direction();
    test_depth_gain();
    test_leg_out_of_the_frame_eases_back();
    test_hidden_leg_inside_the_frame_stays();
    test_smoothing();
    return kg_test_result("retarget");
}
