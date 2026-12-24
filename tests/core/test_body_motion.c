/**
 * @file test_body_motion.c
 * @brief kg/body_motion.h against the Python reference and by hand.
 *
 * Ports test_body_motion.py and test_body_motion_nan.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/body_motion.h"
#include "kg_test.h"

#define ASPECT (16.0 / 9.0)

static kg_body_motion_t motion;
static kg_body_frame_t frame;

/* ---- golden ------------------------------------------------------------- */

static void compare_vec3(const kg_golden_t *g, int first, kg_vec3_t v)
{
    kg_golden_compare(g, first, (double[]){ v.x, v.y, v.z }, 3);
}

static void compare_landmarks(kg_golden_t *g, const kg_landmark_t *actual)
{
    for (int i = 0; i < KG_LANDMARK_COUNT && CHECK(kg_golden_next(g)); i++) {
        kg_golden_compare(
            g, 0, (double[]){ actual[i].x, actual[i].y, actual[i].z, actual[i].visibility }, 4);
    }
}

static void check_hinge(kg_golden_t *g)
{
    static const int joint[] = { KG_L_HIP, KG_L_KNEE, KG_L_ANKLE, KG_L_HEEL, KG_L_FOOT_INDEX };
    kg_side_t side = strcmp(g->field[1], "left") == 0 ? KG_LEFT : KG_RIGHT;
    double degrees = kg_golden_number(g, 2);
    kg_vec3_t points[KG_LANDMARK_COUNT] = { { 0 } };

    CHECK(kg_golden_next(g));
    for (int i = 0; i < 5; i++) {
        points[joint[i] + side] = kg_vec3(kg_golden_number(g, 3 * i),
                                          kg_golden_number(g, 3 * i + 1),
                                          kg_golden_number(g, 3 * i + 2));
    }
    kg_set_knee_flexion(points, side, degrees);
    CHECK(kg_golden_next(g));
    for (int i = 0; i < 5; i++) {
        compare_vec3(g, 3 * i, points[joint[i] + side]);
    }
}

/** Reads the inputs of a frame, whose lines also have the expected joints. */
static void check_frame(kg_golden_t *g)
{
    static const char *const names[] = { "tracking", "holding", "resting" };
    const double t = kg_golden_number(g, 1);
    const double aspect = kg_golden_number(g, 2);
    const double left = kg_golden_number(g, 3);
    const double right = kg_golden_number(g, 4);
    const bool has_image = g->field[5][0] == '1';
    const bool has_world = g->field[6][0] == '1';
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
    kg_vec3_t expected[KG_LANDMARK_COUNT];
    bool seen[KG_LANDMARK_COUNT];

    for (int i = 0; i < KG_LANDMARK_COUNT && CHECK(kg_golden_next(g)); i++) {
        double v[10];

        for (int k = 0; k < 10; k++) {
            v[k] = kg_golden_number(g, k);
        }
        image[i] = (kg_landmark_t){ v[0], v[1], v[2], v[3] };
        world[i] = (kg_landmark_t){ v[4], v[5], v[6], 0.95 };
        expected[i] = kg_vec3(v[7], v[8], v[9]);
        seen[i] = g->field[10][0] == '1';
    }
    kg_body_motion_update(&motion, t, has_image ? image : NULL, has_world ? world : NULL, aspect,
                          left, right, &frame);
    CHECK(kg_golden_next(g));
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        if (!CHECK_NEAR(frame.point[i].x, expected[i].x, 1e-9)
            | !CHECK_NEAR(frame.point[i].y, expected[i].y, 1e-9)
            | !CHECK_NEAR(frame.point[i].z, expected[i].z, 1e-9)
            | !CHECK(frame.seen[i] == seen[i])) {
            printf("        joint %d of the frame before line %d\n", i, g->line);
        }
    }
    CHECK_TEXT(names[frame.state], g->field[1]);
    kg_golden_compare(g, 2, (double[]){ frame.root.x, frame.root.y }, 2);
}

static void test_golden_body_motion(void)
{
    static kg_golden_t g;
    kg_landmark_t world[KG_LANDMARK_COUNT];
    kg_landmark_t image[KG_LANDMARK_COUNT];

    if (!kg_golden_open(&g, "body_motion.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        if (strcmp(g.field[0], "world") == 0) {
            kg_synthetic_world_landmarks(kg_golden_number(&g, 1), kg_golden_number(&g, 2),
                                         g.field[3][0] == '1', world);
            compare_landmarks(&g, world);
        } else if (strcmp(g.field[0], "image") == 0) {
            kg_image_landmarks_from_world(world, kg_golden_number(&g, 1),
                                          kg_golden_number(&g, 2), image);
            compare_landmarks(&g, image);
        } else if (strcmp(g.field[0], "hinge") == 0) {
            check_hinge(&g);
        } else if (strcmp(g.field[0], "motion") == 0) {
            kg_body_motion_init(&motion, g.field[1][0] == '1');
        } else if (CHECK(strcmp(g.field[0], "frame") == 0)) {
            check_frame(&g);
        }
    }
}

/* ---- by hand ------------------------------------------------------------ */

/** A standing person in the picture with the hips at @p x. */
static void picture(kg_landmark_t *image, double visibility, double x)
{
    const kg_vec3_t *rest = kg_rest_pose();

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        image[i] =
            (kg_landmark_t){ x + rest[i].x * 0.2, 0.55 - rest[i].y * 0.4, 0.0, visibility };
    }
}

static double flexion(const kg_vec3_t *points, kg_side_t side)
{
    return kg_knee_flexion_deg(points[KG_L_HIP + side], points[KG_L_KNEE + side],
                               points[KG_L_ANKLE + side]);
}

static double distance(kg_vec3_t a, kg_vec3_t b)
{
    return kg_vec3_length(kg_vec3_sub(a, b));
}

static void update(double t, const kg_landmark_t *image, const kg_landmark_t *world)
{
    kg_body_motion_update(&motion, t, image, world, ASPECT, NAN, NAN, &frame);
}

static void test_visibility_gate(void)
{
    static const double visibility[] = { 0.45, 0.55, 0.35, 0.25, 0.45, 0.5, 0.3 };
    static const bool expected[] = { false, true, true, false, false, true, true };
    bool seen = false;

    for (int i = 0; i < 7; i++) {
        seen = kg_visibility_gate(seen, visibility[i], KG_VISIBILITY_ON, KG_VISIBILITY_OFF);
        CHECK(seen == expected[i]);
    }
    CHECK(!kg_visibility_gate(true, NAN, KG_VISIBILITY_ON, KG_VISIBILITY_OFF));
}

static void test_scene_axes(void)
{
    kg_vec3_t v = kg_to_scene(kg_vec3(0.1, 0.2, 0.3));

    CHECK(v.x == 0.1 && v.y == -0.2 && v.z == -0.3);
}

static void test_lengths_do_not_depend_on_the_place_in_the_picture(void)
{
    static const double x[] = { 0.3, 0.7 };
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
    double thigh[2];

    kg_synthetic_world_landmarks(0.0, 0.0, false, world);
    for (int i = 0; i < 2; i++) {
        kg_body_motion_init(&motion, false);
        picture(image, 0.95, x[i]);
        update(0.0, image, world);
        CHECK(frame.state == KG_MOTION_TRACKING);
        thigh[i] = distance(frame.point[KG_L_HIP], frame.point[KG_L_KNEE]);
    }
    CHECK_NEAR(thigh[0], thigh[1], 1e-6);
}

static void test_root_follows_the_person_with_a_dead_band(void)
{
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];

    kg_synthetic_world_landmarks(0.0, 0.0, false, world);
    kg_body_motion_init(&motion, false);
    for (int k = 0; k < 40; k++) {
        picture(image, 0.95, 0.5 + (k % 2 == 0 ? 0.002 : -0.002)); /* detector jitter */
        update(k / 30.0, image, world);
    }
    CHECK(frame.root.x == 0.0);
    picture(image, 0.95, 0.7);
    for (int k = 40; k < 80; k++) {
        update(k / 30.0, image, world);
    }
    CHECK(frame.root.x > 0.1); /* to the right of the view, like in the picture */
}

static void test_encoder_knees_are_exact(void)
{
    static const double degrees[] = { 0.0, 1.0, 45.0, 90.0, 140.0, 160.0 };
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];

    picture(image, 0.95, 0.5);
    kg_synthetic_world_landmarks(30.0, 80.0, false, world);
    for (int i = 0; i < 6; i++) {
        kg_body_motion_init(&motion, true);
        kg_body_motion_update(&motion, 0.0, image, world, ASPECT, degrees[i], NAN, &frame);
        CHECK_NEAR(flexion(frame.point, KG_LEFT), degrees[i], 1e-5);
        CHECK_NEAR(flexion(frame.point, KG_RIGHT), 80.0, 1e-5); /* unknown: the camera's */
    }
}

static void test_hinge(void)
{
    kg_vec3_t points[KG_LANDMARK_COUNT];

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        points[i] = kg_rest_pose()[i];
    }
    kg_set_knee_flexion(points, KG_LEFT, 70.0);
    CHECK_NEAR(flexion(points, KG_LEFT), 70.0, 1e-9);
    CHECK(flexion(points, KG_RIGHT) == 0.0);
    CHECK(points[KG_L_ANKLE].z < -0.1); /* backwards, away from the camera */
    CHECK_NEAR(distance(points[KG_L_KNEE], points[KG_L_ANKLE]), 0.42, 1e-12);
    CHECK_NEAR(distance(points[KG_L_ANKLE], points[KG_L_HEEL]),
               distance(points[KG_R_ANKLE], points[KG_R_HEEL]), 1e-12);
    kg_set_knee_flexion(points, KG_LEFT, 500.0);
    CHECK_NEAR(flexion(points, KG_LEFT), KG_MAX_KNEE_DEG, 1e-9);
    kg_set_knee_flexion(points, KG_LEFT, -30.0);
    CHECK_NEAR(flexion(points, KG_LEFT), 0.0, 1e-5);
}

static void test_lost_person_is_held_then_rests(void)
{
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
    double held;

    kg_body_motion_init(&motion, false);
    kg_synthetic_world_landmarks(90.0, 90.0, false, world);
    picture(image, 0.95, 0.5);
    for (int k = 0; k < 60; k++) {
        update(k / 30.0, image, world);
    }
    held = flexion(frame.point, KG_LEFT);
    CHECK_NEAR(held, 90.0, 0.5);
    update(2.5, NULL, NULL);
    CHECK(frame.state == KG_MOTION_RESTING);
    CHECK_NEAR(flexion(frame.point, KG_LEFT), held, 1e-9);
    update(3.5, NULL, NULL); /* exactly KG_MOTION_HOLD_S */
    CHECK_NEAR(flexion(frame.point, KG_LEFT), held, 1e-9);
    update(3.53, NULL, NULL);
    CHECK(flexion(frame.point, KG_LEFT) < held - 0.1);
    for (int k = 1; k < 200; k++) {
        update(3.53 + k / 30.0, NULL, NULL);
    }
    CHECK(flexion(frame.point, KG_LEFT) < 3.0);
    CHECK(frame.point[KG_L_HIP].x > 0.0 && frame.point[KG_R_HIP].x < 0.0);
    CHECK(frame.point[KG_L_SHOULDER].y > frame.point[KG_L_HIP].y);
}

static void test_joint_outside_the_picture_is_not_followed(void)
{
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];

    kg_body_motion_init(&motion, false);
    kg_synthetic_world_landmarks(0.0, 0.0, false, world);
    picture(image, 0.95, 0.5);
    image[KG_L_ANKLE].y = 1.2;
    update(0.0, image, world);
    CHECK(!frame.seen[KG_L_ANKLE] && frame.seen[KG_R_ANKLE]);
    CHECK(frame.state == KG_MOTION_HOLDING);
}

static void test_lowest_foot_stands_on_the_floor(void)
{
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
    double lowest = INFINITY;

    kg_body_motion_init(&motion, false);
    picture(image, 0.95, 0.5);
    kg_synthetic_world_landmarks(100.0, 0.0, false, world);
    for (int k = 0; k < 70; k++) {
        update(k / 30.0, image, world);
    }
    for (int i = KG_L_ANKLE; i <= KG_R_FOOT_INDEX; i++) {
        lowest = fmin(lowest, frame.point[i].y);
    }
    CHECK_NEAR(lowest, 0.0, 0.02);
    kg_body_motion_init(&motion, false);
    update(0.0, image, NULL); /* without world landmarks */
    CHECK(frame.state == KG_MOTION_TRACKING);
    CHECK(frame.point[KG_L_SHOULDER].y > frame.point[KG_L_HIP].y);
}

/** Broken coordinates for five frames: the joint is held and comes back at once. */
static void test_joint_without_a_position_is_held(void)
{
    static const double bad[] = { NAN, INFINITY };
    static const int first_bad_frame[] = { 0, 5 };

    for (int n = 0; n < 4; n++) {
        kg_landmark_t world[KG_LANDMARK_COUNT];
        kg_landmark_t broken[KG_LANDMARK_COUNT];
        kg_landmark_t image[KG_LANDMARK_COUNT];

        kg_synthetic_world_landmarks(0.0, 0.0, false, world);
        kg_image_landmarks_from_world(world, ASPECT, 0.45, image);
        memcpy(broken, world, sizeof(world));
        broken[KG_L_KNEE].x = bad[n / 2];
        kg_body_motion_init(&motion, false);
        for (int k = 0; k < 20; k++) {
            bool is_bad = k >= first_bad_frame[n % 2] && k < first_bad_frame[n % 2] + 5;

            update(k / 30.0, image, is_bad ? broken : world);
            CHECK(frame.seen[KG_L_KNEE] == !is_bad);
            for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
                CHECK(isfinite(kg_vec3_length(frame.point[i])));
            }
        }
        CHECK(frame.state == KG_MOTION_TRACKING);
    }
}

/** An infinite image position must not move the figure away for good. */
static void test_infinite_picture_position_leaves_the_root(void)
{
    kg_landmark_t world[KG_LANDMARK_COUNT];
    kg_landmark_t image[KG_LANDMARK_COUNT];

    kg_synthetic_world_landmarks(0.0, 0.0, false, world);
    picture(image, 0.95, 0.5);
    image[KG_L_HIP].x = INFINITY;
    kg_body_motion_init(&motion, false);
    update(0.0, image, world);
    CHECK(frame.root.x == 0.0);
}

int main(void)
{
    test_golden_body_motion();
    test_visibility_gate();
    test_scene_axes();
    test_lengths_do_not_depend_on_the_place_in_the_picture();
    test_root_follows_the_person_with_a_dead_band();
    test_encoder_knees_are_exact();
    test_hinge();
    test_lost_person_is_held_then_rests();
    test_joint_outside_the_picture_is_not_followed();
    test_lowest_foot_stands_on_the_floor();
    test_joint_without_a_position_is_held();
    test_infinite_picture_position_leaves_the_root();
    return kg_test_result("body_motion");
}
