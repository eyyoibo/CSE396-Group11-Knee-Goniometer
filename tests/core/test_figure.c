/**
 * @file test_figure.c
 * @brief kg/figure.h against the Python reference and by hand.
 *
 * Ports the geometry of test_figure3d.py and test_stick_figure_2d.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/figure.h"
#include "kg_test.h"

/* ---- golden ------------------------------------------------------------- */

static kg_point_t point_at(const kg_golden_t *g, int first)
{
    return (kg_point_t){ kg_golden_number(g, first), kg_golden_number(g, first + 1) };
}

static void check_leg(const kg_golden_t *g)
{
    const kg_leg_lengths_t lengths = { kg_golden_number(g, 3), kg_golden_number(g, 4),
                                       kg_golden_number(g, 5) };
    kg_leg_points_t leg = kg_leg_points(point_at(g, 1), lengths, kg_golden_number(g, 6),
                                        kg_golden_number(g, 7), g->field[8][0] == '1');

    kg_golden_compare(g, 9,
                      (double[]){ leg.knee.x, leg.knee.y, leg.ankle.x, leg.ankle.y, leg.toe.x,
                                  leg.toe.y },
                      6);
}

static void check_pose(kg_golden_t *g)
{
    const double knee[2] = { kg_golden_number(g, 1), kg_golden_number(g, 2) };
    const double ankle[2] = { kg_golden_number(g, 3), kg_golden_number(g, 4) };
    kg_pose_t pose = kg_encoder_pose(knee, ankle, g->field[5][0] == '1');
    kg_joints_t joints = kg_pose_joints(&pose);

    /* both structures hold only vectors, in the order of the file */
    CHECK(sizeof(pose) == 13 * 3 * sizeof(double) && sizeof(joints) == 17 * 3 * sizeof(double));
    kg_golden_compare(g, 6, &pose.up.x, 13 * 3);
    CHECK(kg_golden_next(g));
    kg_golden_compare(g, 1, &joints.top.x, 17 * 3);
    CHECK(kg_golden_next(g));
    kg_golden_compare(g, 1,
                      (double[]){ kg_pose_knee_flexion_deg(&pose, KG_LEFT),
                                  kg_pose_knee_flexion_deg(&pose, KG_RIGHT),
                                  kg_pose_ground_offset(&pose) },
                      3);
}

static void check_camera(const kg_golden_t *g, kg_orbit_camera_t *camera)
{
    const char *event = g->field[0];
    double v[10] = { 0.0 };

    for (int i = 1; i < 10 && i < g->count; i++) {
        v[i] = kg_golden_number(g, i);
    }
    if (strcmp(event, "camera") == 0) {
        *camera = (kg_orbit_camera_t){ v[1], v[2], v[3], v[4], { v[5], v[6] }, { v[7], v[8], v[9] } };
    } else if (strcmp(event, "project") == 0) {
        kg_projected_t p = kg_orbit_camera_project(camera, kg_vec3(v[1], v[2], v[3]));
        kg_golden_compare(g, 4, (double[]){ p.screen.x, p.screen.y, p.depth, p.scale }, 4);
    } else if (strcmp(event, "drag") == 0) {
        kg_orbit_camera_drag(camera, v[1], v[2], v[3]);
        kg_golden_compare(g, 4, (double[]){ camera->yaw_deg, camera->pitch_deg }, 2);
    } else if (strcmp(event, "zoom") == 0) {
        kg_orbit_camera_zoom(camera, v[1]);
        kg_golden_compare(g, 2, &camera->zoom, 1);
    } else if (CHECK(strcmp(event, "knee") == 0)) {
        double angle =
            kg_knee_angle_from_screen(camera, v[1], (kg_point_t){ v[2], v[3] }, v[4] == 1.0);
        kg_golden_compare(g, 5, &angle, 1);
    }
}

static void test_golden_figure(void)
{
    static kg_golden_t g;
    kg_orbit_camera_t camera = { 0 };

    if (!kg_golden_open(&g, "figure.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        if (strcmp(g.field[0], "leg") == 0) {
            check_leg(&g);
        } else if (strcmp(g.field[0], "distance") == 0) {
            double d = kg_distance_to_segment(point_at(&g, 1), point_at(&g, 3), point_at(&g, 5));
            kg_golden_compare(&g, 7, &d, 1);
        } else if (strcmp(g.field[0], "pose") == 0) {
            check_pose(&g);
        } else {
            check_camera(&g, &camera);
        }
    }
}

/* ---- by hand ------------------------------------------------------------ */

static kg_orbit_camera_t camera_at(double yaw, double pitch)
{
    return (kg_orbit_camera_t){ yaw, pitch, 1.0, 100.0, { 200.0, 200.0 }, { 0.1, 0.02, 0.0 } };
}

static void test_leg_directions(void)
{
    const kg_leg_lengths_t lengths = { 10.0, 10.0, 3.0 };
    const kg_point_t origin = { 0.0, 0.0 };
    kg_leg_points_t leg = kg_leg_points(origin, lengths, 0.0, 0.0, false);

    CHECK_NEAR(leg.ankle.y, 20.0, 1e-12);
    CHECK_NEAR(leg.toe.x, 3.0, 1e-12); /* the foot points forward */
    leg = kg_leg_points(origin, lengths, 90.0, 0.0, false);
    CHECK_NEAR(leg.ankle.x, -10.0, 1e-12); /* the knee folds backwards */
    leg = kg_leg_points(origin, lengths, 90.0, 0.0, true);
    CHECK_NEAR(leg.ankle.y, 10.0, 1e-12); /* sitting: the shank hangs down */
    leg = kg_leg_points(origin, lengths, 0.0, 20.0, false);
    CHECK(leg.toe.y < 20.0); /* dorsiflexion lifts the toes */
    leg = kg_leg_points(origin, lengths, NAN, INFINITY, false);
    CHECK_NEAR(leg.ankle.y, 20.0, 1e-12);
}

static void test_distance_to_segment(void)
{
    const kg_point_t a = { 0.0, 0.0 };
    const kg_point_t b = { 10.0, 0.0 };

    CHECK_NEAR(kg_distance_to_segment((kg_point_t){ 5.0, 3.0 }, a, b), 3.0, 1e-12);
    CHECK_NEAR(kg_distance_to_segment((kg_point_t){ 13.0, 4.0 }, a, b), 5.0, 1e-12);
    CHECK_NEAR(kg_distance_to_segment((kg_point_t){ 3.0, 4.0 }, a, a), 5.0, 1e-12);
}

static void test_camera_directions_and_limits(void)
{
    kg_orbit_camera_t camera = camera_at(40.0, 20.0);
    kg_projected_t p = kg_orbit_camera_project(&camera, camera.pivot);

    CHECK_NEAR(p.screen.x, 200.0, 1e-12);
    CHECK_NEAR(p.screen.y, 200.0, 1e-12);
    CHECK(p.scale == 1.0);

    camera = camera_at(90.0, 0.0); /* forward now points away from the viewer */
    CHECK(kg_orbit_camera_project(&camera, kg_vec3(1.0, 0.0, 0.0)).scale
          < kg_orbit_camera_project(&camera, kg_vec3(-1.0, 0.0, 0.0)).scale);
    camera = camera_at(0.0, 45.0); /* from above the feet are farther away */
    CHECK(kg_orbit_camera_project(&camera, kg_vec3(0.0, 1.0, 0.0)).depth
          > kg_orbit_camera_project(&camera, kg_vec3(0.0, -1.0, 0.0)).depth);

    camera = camera_at(170.0, 0.0);
    kg_orbit_camera_drag(&camera, 40.0, 1e4, 1.0);
    CHECK_NEAR(camera.yaw_deg, -150.0, 1e-12);
    CHECK(camera.pitch_deg == 75.0);
    kg_orbit_camera_drag(&camera, 0.0, -1e4, 1.0);
    CHECK(camera.pitch_deg == -10.0);
    kg_orbit_camera_zoom(&camera, 1000.0);
    CHECK(camera.zoom == 3.0);
    kg_orbit_camera_zoom(&camera, 1e-6);
    CHECK(camera.zoom == 0.4);
    kg_orbit_camera_reset_view(&camera);
    CHECK(camera.yaw_deg == 35.0 && camera.pitch_deg == 12.0 && camera.zoom == 1.0);
}

/** The angle found for the projected ankle is the angle it was drawn with. */
static void test_dragging_inverts_the_projection(void)
{
    static const double views[][2] = { { 0.0, 0.0 }, { 35.0, 12.0 }, { -60.0, 30.0 }, { 120.0, 5.0 } };
    static const double angles[] = { 0.0, 30.0, 90.0, 120.0 };
    const kg_leg_lengths_t lengths = { KG_FIGURE_THIGH, KG_FIGURE_SHANK, KG_FIGURE_FOOT };
    const double z = KG_FIGURE_HIP_HALF_WIDTH;
    kg_orbit_camera_t camera;

    for (int n = 0; n < 32; n++) {
        const double angle = angles[n / 4 % 4];
        const bool sitting = n >= 16;
        kg_point_t ankle =
            kg_leg_points((kg_point_t){ 0.0, 0.0 }, lengths, angle, 0.0, sitting).ankle;

        camera = camera_at(views[n % 4][0], views[n % 4][1]);
        CHECK_NEAR(kg_knee_angle_from_screen(
                       &camera, z,
                       kg_orbit_camera_project(&camera, kg_vec3(ankle.x, ankle.y, z)).screen,
                       sitting),
                   angle, 0.1);
    }
    camera = camera_at(0.0, 0.0);
    CHECK(kg_knee_angle_from_screen(&camera, z, (kg_point_t){ 350.0, 290.0 }, false) == 0.0);
    CHECK(kg_knee_angle_from_screen(&camera, z, (kg_point_t){ 190.0, -30.0 }, false)
          == KG_MAX_DRAG_KNEE_DEG);
}

static void test_ground_offset(void)
{
    const double both[2] = { 90.0, 90.0 };
    const double one[2] = { 90.0, 0.0 };
    const double none[2] = { 0.0, 0.0 };
    kg_pose_t pose = kg_standing_pose();

    CHECK(kg_pose_ground_offset(&pose) == 0.0);
    pose = kg_encoder_pose(both, none, false);
    CHECK(kg_pose_ground_offset(&pose) > 0.3);
    pose = kg_encoder_pose(one, none, false); /* the other foot is still on the floor */
    CHECK_NEAR(kg_pose_ground_offset(&pose), 0.0, 1e-9);
}

int main(void)
{
    test_golden_figure();
    test_leg_directions();
    test_distance_to_segment();
    test_camera_directions_and_limits();
    test_dragging_inverts_the_projection();
    test_ground_offset();
    return kg_test_result("figure");
}
