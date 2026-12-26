/**
 * @file test_figure2d.c
 * @brief Tests of the 2D figure: geometry, synthetic person, calm movement.
 *
 * The reference numbers were computed with the phone app's figure2d.ts and
 * syntheticPose.ts.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/figure2d.h"
#include "kg/vec3.h"

#include "kg_test.h"

#define ASPECT (640.0 / 480.0)
#define PI 3.14159265358979323846

static void side_view(double left, double right, kg_landmark_t *image, kg_landmark_t *world)
{
    const kg_person_options_t options = kg_person_options();

    kg_synthetic_person(left, right, &options, ASPECT, image, world);
}

/* -------------------------------------------------------------- geometry */

static void test_rotate(void)
{
    const kg_vec2_t v = kg_vec2_rotate(kg_vec2(1.0, 0.0), PI / 2.0);

    CHECK_NEAR(v.x, 0.0, 1e-12);
    CHECK_NEAR(v.y, 1.0, 1e-12);
}

static void test_fit(void)
{
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_vec2_t points[KG_LANDMARK_COUNT];
    const kg_fit_t next = { 2.0, 10.0, 20.0 };
    const kg_fit_t before = { 1.0, 0.0, 0.0 };
    double lowest = 0.0;
    kg_fit_t fit;

    side_view(60.0, 30.0, image, NULL);
    fit = kg_fit_body(image, 640.0, 480.0, 300.0, 400.0, 0.5);
    CHECK_NEAR(fit.scale, 0.716422802015, 1e-9);
    CHECK_NEAR(fit.offset_x, -85.74249325675365, 1e-9);
    CHECK_NEAR(fit.offset_y, -8.440552382637577, 1e-9);
    kg_image_points(image, 640.0, 480.0, points);
    for (int i = KG_L_HEEL; i <= KG_R_FOOT_INDEX; i++) {
        lowest = fmax(lowest, kg_apply_fit(points[i], fit).y);
    }
    CHECK_NEAR(lowest, KG_FIGURE2D_GROUND * 400.0, 1e-9);
    CHECK_NEAR((kg_apply_fit(points[KG_L_HIP], fit).x + kg_apply_fit(points[KG_R_HIP], fit).x) / 2,
               150.0, 1e-9);

    CHECK(kg_blend_fit(NULL, next, 0.2).scale == 2.0);
    fit = kg_blend_fit(&before, next, 0.5);
    CHECK(fit.scale == 1.5 && fit.offset_x == 5.0 && fit.offset_y == 10.0);
}

static void test_shank_and_dragging(void)
{
    const kg_vec2_t hip = kg_vec2(100.0, 100.0);
    const kg_vec2_t knee = kg_vec2(100.0, 200.0);

    for (int sign = -1; sign <= 1; sign += 2) {
        const kg_vec2_t ankle = kg_shank_at(hip, knee, 70.0, 90.0, sign);

        CHECK_NEAR(hypot(ankle.x - knee.x, ankle.y - knee.y), 90.0, 1e-9);
        CHECK_NEAR(kg_flexion_towards(hip, knee, ankle), 70.0, 1e-9);
        CHECK_NEAR(kg_flexion_dragged(hip, knee, ankle, sign), 70.0, 1e-9);
        CHECK(kg_flexion_dragged(hip, knee, ankle, -sign) == 0.0); /* in front of the knee */
    }
    CHECK(kg_flexion_towards(hip, hip, knee) == 0.0);
    CHECK(kg_flexion_dragged(hip, knee, kg_vec2(99.0, 100.0), 1) == 140.0);
    CHECK(kg_flexion_dragged(hip, knee, kg_vec2(101.0, 100.0), 1) == 140.0);
}

static void test_bend_sign(void)
{
    const kg_vec2_t o = kg_vec2(0.0, 0.0);
    const kg_vec2_t knee = kg_vec2(0.0, 100.0);
    const kg_vec2_t foot = kg_vec2(0.0, 200.0);

    CHECK(kg_bend_sign(o, knee, kg_vec2(-50.0, 150.0), o, o) == 1);
    CHECK(kg_bend_sign(o, knee, kg_vec2(50.0, 150.0), o, o) == -1);
    CHECK(kg_bend_sign(o, knee, foot, foot, kg_vec2(30.0, 200.0)) == 1);
    CHECK(kg_bend_sign(o, knee, foot, foot, kg_vec2(-30.0, 200.0)) == -1);
}

static void test_tags(void)
{
    const kg_box_t box = { 300.0, 260.0, 38.0, 206.0 };
    const kg_size2_t tag = { 46.0, 22.0 };
    kg_vec2_t a = kg_knee_tag_at(kg_vec2(150, 50), kg_vec2(150, 150), 1, 14.0, tag, box);
    kg_vec2_t b;

    CHECK_NEAR(a.x, 187.0, 1e-9);
    CHECK_NEAR(a.y, 150.0, 1e-9);
    a = kg_knee_tag_at(kg_vec2(150, 50), kg_vec2(150, 150), -1, 14.0, tag, box);
    CHECK_NEAR(a.x, 113.0, 1e-9);
    a = kg_knee_tag_at(kg_vec2(290, 100), kg_vec2(290, 200), 1, 14.0, tag, box);
    CHECK(a.x == 275.0 && a.y == 195.0);
    a = kg_knee_tag_at(kg_vec2(10, 10), kg_vec2(10, 10), -1, 0.0, tag, box);
    CHECK(a.x == 25.0 && a.y == 49.0);

    a = kg_vec2(100.0, 100.0);
    b = kg_vec2(110.0, 105.0);
    kg_separate_tags(&a, &b, tag, box);
    CHECK(b.y - a.y == 26.0 && a.x == b.x);
    a = kg_vec2(0.0, 0.0);
    b = kg_vec2(100.0, 0.0);
    kg_separate_tags(&a, &b, tag, box);
    CHECK(a.x == 0.0 && a.y == 0.0 && b.x == 100.0 && b.y == 0.0);
}

static void test_protractor(void)
{
    kg_protractor_t arc = kg_protractor(kg_vec2(0, 0), kg_vec2(0, 100), 45.0, 30.0, 1);

    CHECK_NEAR(arc.start.x, 0.0, 1e-12);
    CHECK_NEAR(arc.start.y, 130.0, 1e-12);
    CHECK_NEAR(arc.start_deg, 90.0, 1e-12);
    CHECK(arc.sweep_deg == 45.0 && arc.tick_count == 5);
    CHECK(kg_protractor(kg_vec2(0, 0), kg_vec2(0, 100), 0.0, 30.0, -1).sweep_deg == 0.0);
    CHECK(kg_protractor(kg_vec2(0, 0), kg_vec2(0, 100), 999.0, 30.0, 1).tick_count == 19);

    arc = kg_protractor(kg_vec2(10, 5), kg_vec2(40, 90), 73.0, 26.0, -1);
    CHECK(arc.sweep_deg == -73.0 && arc.tick_count == 8);
    CHECK_NEAR(arc.start.x, 48.7, 0.051);
    CHECK_NEAR(arc.end.y, 88.9, 0.051);
    CHECK_NEAR(arc.tick[1][0].x, 50.81327247634037, 1e-9);
    CHECK_NEAR(arc.tick[7][1].y, 90.25410008941029, 1e-9);
    CHECK_NEAR(arc.label_at.x, 74.7949786699552, 1e-9);
    CHECK_NEAR(arc.label_at.y, 113.52253088758441, 1e-9);
}

/* ------------------------------------------------------ synthetic person */

typedef struct {
    double knee[2];
    int landmark;
    double image[4];
    double world[3];
} reference_t;

static const reference_t REFERENCE[] = {
    { { 60, 30 }, 0, { 0.411111151578, 0.276563356446, 0, 0.98 },
      { -0.326284656841, -0.692931480988, 0 } },
    { { 60, 30 }, 7, { 0.442690098946, 0.268142303815, -0.075, 0.98 },
      { -0.226284656841, -0.712931480988, -0.075 } },
    { { 60, 30 }, 11, { 0.457312347523, 0.371330508576, -0.18, 0.98 },
      { -0.17998086968, -0.46785949468, -0.18 } },
    { { 60, 30 }, 14, { 0.395785690313, 0.467381788442, 0.2, 0.7 },
      { -0.374815284179, -0.239737705, 0.2 } },
    { { 60, 30 }, 19, { 0.310100813298, 0.560455385756, -0.2, 0.9 },
      { -0.646150728059, -0.018687911379, -0.2 } },
    { { 60, 30 }, 20, { 0.310100813298, 0.560455385756, 0.2, 0.5 },
      { -0.646150728059, -0.018687911379, 0.2 } },
    { { 60, 30 }, 21, { 0.317365781817, 0.531277345728, -0.2, 0.9 },
      { -0.623144994417, -0.087985756445, -0.2 } },
    { { 60, 30 }, 24, { 0.514148411633, 0.56832398002, 0.1, 0.8 }, { 0, 0, 0.1 } },
    { { 60, 30 }, 25, { 0.430621033676, 0.721611410533, -0.1, 0.98 },
      { -0.264503363532, 0.364057647469, -0.1 } },
    { { 60, 30 }, 28, { 0.498467689396, 0.925620359241, 0.1, 0.8 },
      { -0.049655620417, 0.848578900648, 0.1 } },
    { { 60, 30 }, 29, { 0.504798956788, 0.912274377601, -0.1, 0.98 },
      { -0.029606607009, 0.816882194255, -0.1 } },
    { { 60, 30 }, 32, { 0.435309794659, 0.955094043451, 0.1, 0.8 },
      { -0.249655620417, 0.918578900648, 0.1 } },
    { { 0, 0 }, 0, { 0.468421052632, 0.228421052632, 0, 0.98 }, { -0.1, -0.73, 0 } },
    { { 0, 0 }, 7, { 0.5, 0.22, -0.075, 0.98 }, { 0, -0.75, -0.075 } },
    { { 0, 0 }, 11, { 0.5, 0.325263157895, -0.18, 0.98 }, { 0, -0.5, -0.18 } },
    { { 0, 0 }, 14, { 0.5, 0.451578947368, 0.2, 0.7 }, { 0, -0.2, 0.2 } },
    { { 0, 0 }, 19, { 0.473886542486, 0.594741760038, -0.2, 0.9 },
      { -0.082692615462, 0.140011680089, -0.2 } },
    { { 0, 0 }, 20, { 0.473886542486, 0.594741760038, 0.2, 0.5 },
      { -0.082692615462, 0.140011680089, 0.2 } },
    { { 0, 0 }, 21, { 0.466273978211, 0.553307938468, -0.2, 0.9 },
      { -0.106799068999, 0.041606353862, -0.2 } },
    { { 0, 0 }, 24, { 0.5, 0.535789473684, 0.1, 0.8 }, { 0, 0, 0.1 } },
    { { 0, 0 }, 25, { 0.5, 0.725263157895, -0.1, 0.98 }, { 0, 0.45, -0.1 } },
    { { 0, 0 }, 28, { 0.5, 0.906315789474, 0.1, 0.8 }, { 0, 0.88, 0.1 } },
    { { 0, 0 }, 29, { 0.518947368421, 0.931578947368, -0.1, 0.98 }, { 0.06, 0.94, -0.1 } },
    { { 0, 0 }, 32, { 0.436842105263, 0.935789473684, 0.1, 0.8 }, { -0.2, 0.95, 0.1 } },
    { { 130, 95 }, 0, { 0.32235289692, 0.493347572542, 0, 0.98 },
      { -0.613210057892, -0.50968607268, 0 } },
    { { 130, 95 }, 7, { 0.353931844289, 0.48492651991, -0.075, 0.98 },
      { -0.513210057892, -0.52968607268, -0.075 } },
    { { 130, 95 }, 11, { 0.389061724966, 0.577474547243, -0.18, 0.98 },
      { -0.401965435749, -0.309884507765, -0.18 } },
    { { 130, 95 }, 14, { 0.294365278362, 0.573786186531, 0.2, 0.7 },
      { -0.701837516661, -0.318644364455, 0.2 } },
    { { 130, 95 }, 19, { 0.184847855368, 0.555869319015, -0.2, 0.9 },
      { -1.048642689475, -0.361196924807, -0.2 } },
    { { 130, 95 }, 20, { 0.184847855368, 0.555869319015, 0.2, 0.5 },
      { -1.048642689475, -0.361196924807, 0.2 } },
    { { 130, 95 }, 21, { 0.196818742885, 0.555101389573, -0.2, 0.9 },
      { -1.010734879004, -0.363020757232, -0.2 } },
    { { 130, 95 }, 24, { 0.51599817836, 0.707952234723, 0.1, 0.8 }, { 0, 0, 0.1 } },
    { { 130, 95 }, 25, { 0.37699825615, 0.747346028773, -0.1, 0.98 },
      { -0.44016642033, 0.093560260868, -0.1 } },
    { { 130, 95 }, 28, { 0.480419024301, 0.953818419905, 0.1, 0.8 },
      { -0.112667321185, 0.583932189808, 0.1 } },
    { { 130, 95 }, 29, { 0.502949190061, 0.884076316937, -0.1, 0.98 },
      { -0.041321796279, 0.418294695258, -0.1 } },
    { { 130, 95 }, 32, { 0.417261129565, 0.983292104116, 0.1, 0.8 },
      { -0.312667321185, 0.653932189808, 0.1 } },
};

static void test_same_person_as_on_the_phone(void)
{
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];

    for (size_t k = 0; k < sizeof(REFERENCE) / sizeof(REFERENCE[0]); k++) {
        const reference_t *r = &REFERENCE[k];
        const int i = r->landmark;

        side_view(r->knee[0], r->knee[1], image, world);
        CHECK_NEAR(image[i].x, r->image[0], 1e-9);
        CHECK_NEAR(image[i].y, r->image[1], 1e-9);
        CHECK_NEAR(image[i].z, r->image[2], 1e-9);
        CHECK_NEAR(image[i].visibility, r->image[3], 1e-9);
        CHECK_NEAR(world[i].x, r->world[0], 1e-9);
        CHECK_NEAR(world[i].y, r->world[1], 1e-9);
        CHECK_NEAR(world[i].z, r->world[2], 1e-9);
    }
}

/** Knee angle of world landmarks. */
static double knee_of(const kg_landmark_t *p, int s)
{
    return kg_flexion_towards(kg_vec2(p[KG_L_HIP + s].x, p[KG_L_HIP + s].y),
                              kg_vec2(p[KG_L_KNEE + s].x, p[KG_L_KNEE + s].y),
                              kg_vec2(p[KG_L_ANKLE + s].x, p[KG_L_ANKLE + s].y));
}

static void test_person_options(void)
{
    kg_person_options_t options = kg_person_options();
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];

    /* a longer thigh, looking to the right: the right side is near */
    options.near_side = KG_RIGHT;
    options.thigh_m = 0.50;
    kg_synthetic_person(80.0, NAN, &options, ASPECT, image, world);
    CHECK_NEAR(knee_of(world, KG_LEFT), 80.0, 1e-9);
    CHECK_NEAR(knee_of(world, KG_RIGHT), 0.0, 1e-5);
    CHECK_NEAR(hypot(world[KG_L_KNEE].x - world[KG_L_HIP].x, world[KG_L_KNEE].y), 0.5, 1e-9);
    CHECK(world[KG_R_HIP].z < 0.0 && world[KG_L_HIP].z > 0.0);
    CHECK(image[KG_R_KNEE].visibility > image[KG_L_KNEE].visibility);
    CHECK(world[KG_L_FOOT_INDEX].x > world[KG_L_HEEL].x);

    /* sitting: only the shanks move */
    options = kg_person_options();
    options.sitting = true;
    for (int knee = 0; knee <= 120; knee += 30) {
        kg_synthetic_person(knee, 90.0, &options, ASPECT, image, world);
        CHECK_NEAR(knee_of(world, KG_LEFT), knee, 1e-5);
        CHECK_NEAR(world[KG_L_KNEE].y, 0.0, 1e-12);
        CHECK_NEAR(world[KG_R_ANKLE].x, world[KG_R_KNEE].x, 1e-12);
        CHECK_NEAR(image[KG_R_FOOT_INDEX].y, 0.94, 0.005); /* the resting foot on the floor */
    }
}

/* ------------------------------------------------------- the moving figure */

typedef struct {
    kg_figure2d_t figure;
    kg_figure2d_input_t input;
    double fps;
    double largest_step; /**< Largest way of a point between two updates, body lengths */
} run_t;

static void run_init(run_t *run, double fps)
{
    memset(run, 0, sizeof(*run));
    kg_figure2d_init(&run->figure);
    run->fps = fps;
    run->input.aspect = ASPECT;
    run->input.camera = KG_CAMERA_OFF;
    run->input.knee_deg[0] = run->input.knee_deg[1] = NAN;
}

static void run_update(run_t *run, kg_camera_event_t event, const kg_landmark_t *image)
{
    const kg_figure2d_t before = run->figure;

    run->input.camera = event;
    run->input.image = image;
    kg_figure2d_update(&run->figure, &run->input);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        const kg_vec2_t p = run->figure.point[i];

        CHECK(isfinite(p.x) && isfinite(p.y));
        if (before.primed && run->figure.opacity[i] > 0.1) {
            run->largest_step = fmax(run->largest_step, hypot(p.x - before.point[i].x,
                                                              p.y - before.point[i].y));
        }
    }
    run->input.t += 1.0 / run->fps;
}

static void run_for(run_t *run, kg_camera_event_t event, const kg_landmark_t *image,
                    double seconds)
{
    for (int i = 0; i < (int)lround(seconds * run->fps); i++) {
        run_update(run, event, image);
    }
}

/** Largest distance between the shown points and those of @p other. */
static double difference(const kg_figure2d_t *a, const kg_figure2d_t *b)
{
    double worst = 0.0;

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        worst = fmax(worst, hypot(a->point[i].x - b->point[i].x, a->point[i].y - b->point[i].y));
    }
    return worst;
}

static kg_figure2d_view_t make_view(double width, double height)
{
    kg_figure2d_view_t view = { width, height, 38.0, { 46.0, 22.0 }, 26.0, 14.0, { NAN, NAN },
                                { NAN, NAN } };

    return view;
}

static void test_lost_and_found(void)
{
    static const double rates[3] = { 15.0, 30.0, 60.0 };
    kg_person_options_t options = kg_person_options();
    kg_landmark_t image[KG_LANDMARK_COUNT];

    options.near_side = KG_RIGHT;
    kg_synthetic_person(80.0, 70.0, &options, ASPECT, image, NULL);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        image[i].x = 0.5 + (image[i].x - 0.5) * 0.8 - 0.1; /* smaller, not in the middle */
        image[i].y = 0.5 + (image[i].y - 0.5) * 0.8;
    }
    for (int k = 0; k < 3; k++) {
        kg_figure2d_t held;
        run_t run;

        run_init(&run, rates[k]);
        run_for(&run, KG_CAMERA_NO_PERSON, NULL, 0.5);
        CHECK(run.figure.presence.state == KG_BODY_REST);
        held = run.figure;
        run_for(&run, KG_CAMERA_NO_PERSON, NULL, 0.5);
        CHECK(difference(&run.figure, &held) == 0.0);

        run_for(&run, KG_CAMERA_PERSON, image, 1.0);
        CHECK(run.figure.presence.state == KG_BODY_TRACKING);
        CHECK_NEAR(run.figure.point[KG_L_HIP].x, 0.0, 1e-9);
        CHECK(run.figure.point[KG_L_FOOT_INDEX].x > run.figure.point[KG_L_HEEL].x);
        CHECK(run.figure.bend[0] == 1.0 && run.figure.bend[1] == 1.0);
        CHECK(kg_figure2d_near(&run.figure) == KG_RIGHT); /* the leg that is drawn on top */
        held = run.figure;
        run_for(&run, KG_CAMERA_NO_PERSON, NULL, 0.55);
        CHECK(run.figure.presence.state == KG_BODY_HOLD);
        CHECK(kg_figure2d_near(&run.figure) == KG_RIGHT);
        CHECK(difference(&run.figure, &held) < 1e-12);
        run.largest_step = 0.0;
        run_for(&run, KG_CAMERA_NO_PERSON, NULL, 1.2);
        CHECK(run.figure.presence.state == KG_BODY_REST);
        CHECK(run.largest_step < 1.8 / rates[k]);
        CHECK(run.figure.near_side == KG_RIGHT); /* still looks the same way */
        CHECK(run.figure.point[KG_L_FOOT_INDEX].x > run.figure.point[KG_L_HEEL].x);
        held = run.figure;
        run_for(&run, KG_CAMERA_NO_PERSON, NULL, 1.0);
        CHECK(difference(&run.figure, &held) == 0.0);
    }
}

/** "Sitting" is chosen, but the person in the picture stands: nobody sinks into the floor. */
static void test_standing_with_the_sitting_choice(void)
{
    const kg_person_options_t options = kg_person_options();
    kg_landmark_t image[KG_LANDMARK_COUNT];
    run_t run;

    kg_synthetic_person(5.0, 5.0, &options, ASPECT, image, NULL);
    for (int sitting = 0; sitting < 2; sitting++) {
        double lowest = -1.0;

        run_init(&run, 30.0);
        run.input.sitting = sitting != 0;
        run_for(&run, KG_CAMERA_PERSON, image, 2.0);
        CHECK(run.figure.presence.state == KG_BODY_TRACKING);
        for (int i = KG_L_KNEE; i < KG_LANDMARK_COUNT; i++) {
            lowest = fmax(lowest, run.figure.point[i].y);
        }
        CHECK_NEAR(lowest, 0.0, 0.01);
    }
}

static void test_encoders_drive_the_synthetic_person(void)
{
    kg_figure2d_view_t view = make_view(300.0, 400.0);
    kg_figure2d_drawing_t drawing;
    run_t run;

    run_init(&run, 30.0);
    run.input.knees_from_encoders = true;
    run_for(&run, KG_CAMERA_OFF, NULL, 0.1);
    kg_figure2d_layout(&run.figure, &view, &drawing);
    CHECK(!drawing.leg[0].known);
    for (int knee = -5; knee <= 130; knee += 5) {
        run.input.knee_deg[0] = view.knee_deg[0] = knee;
        run.input.knee_deg[1] = view.knee_deg[1] = knee / 2.0;
        run_update(&run, KG_CAMERA_OFF, NULL);
        kg_figure2d_layout(&run.figure, &view, &drawing);
        for (int s = 0; s < 2; s++) {
            const kg_leg_drawing_t *leg = &drawing.leg[s];

            CHECK(leg->known && leg->angle_deg == view.knee_deg[s]);
            CHECK_NEAR(kg_flexion_towards(leg->hip, leg->knee, leg->ankle),
                       fmax(0.0, view.knee_deg[s]), 1e-5);
        }
    }
    /* sitting down is a movement, not a jump; then the hips stay where they are */
    run.largest_step = 0.0;
    run.input.sitting = true;
    run_for(&run, KG_CAMERA_OFF, NULL, 1.2);
    CHECK(run.largest_step < 0.08);
    CHECK(run.figure.seat == 1.0);
    for (int knee = 90; knee >= 0; knee -= 10) {
        const double hip = run.figure.point[KG_L_HIP].y;

        run.input.knee_deg[0] = run.input.knee_deg[1] = knee;
        run_update(&run, KG_CAMERA_OFF, NULL);
        CHECK_NEAR(run.figure.point[KG_L_HIP].y, hip, 1e-9);
        CHECK_NEAR(run.figure.point[KG_L_KNEE].y, hip, 1e-9);
    }
}

/** Turns the person as if the camera stood somewhere else. */
static void turn_world(const kg_landmark_t *world, double deg, kg_landmark_t *out)
{
    const double c = cos(deg * KG_RAD_PER_DEG);
    const double s = sin(deg * KG_RAD_PER_DEG);

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = world[i];
        out[i].x = c * world[i].x + s * world[i].z;
        out[i].z = c * world[i].z - s * world[i].x;
    }
}

static void test_front(void)
{
    kg_person_options_t options = kg_person_options();
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
    kg_landmark_t turned[KG_LANDMARK_COUNT];
    kg_vec2_t point[KG_LANDMARK_COUNT];
    run_t run;

    /* The same picture from wherever the camera looks; one arm is held out sideways. */
    for (int near = KG_LEFT; near <= KG_RIGHT; near++) {
        const double outwards = near == KG_LEFT ? -1.0 : 1.0;

        options.near_side = (kg_side_t)near;
        kg_synthetic_person(80.0, 40.0, &options, ASPECT, image, world);
        world[KG_L_WRIST].z = outwards * 0.7;
        for (int deg = -180; deg < 180; deg += 45) {
            turn_world(world, deg, turned);
            CHECK(kg_front_points(turned, point));
            CHECK_NEAR(point[KG_L_HIP].x, 0.1, 1e-9);
            CHECK_NEAR(point[KG_R_SHOULDER].x, -0.18, 1e-9);
            CHECK_NEAR(point[KG_L_WRIST].x, 0.7, 1e-9);
            CHECK_NEAR(point[KG_L_KNEE].y, world[KG_L_KNEE].y, 1e-12);
        }
    }
    memset(turned, 0, sizeof(turned));
    CHECK(!kg_front_points(turned, point));

    /* Without a camera; the way between the views is a movement, not a jump. */
    run_init(&run, 30.0);
    run.input.knees_from_encoders = true;
    run.input.knee_deg[0] = 80.0;
    run.input.knee_deg[1] = 40.0;
    run_for(&run, KG_CAMERA_OFF, NULL, 1.0);
    {
        const kg_figure2d_t side = run.figure;

        run.largest_step = 0.0;
        run.input.from_front = true;
        run_for(&run, KG_CAMERA_OFF, NULL, 1.0);
        CHECK(run.largest_step < 0.12);
        CHECK(run.figure.front == 1.0);
        CHECK(run.figure.point[KG_L_HIP].x > 0.04 && run.figure.point[KG_R_HIP].x < -0.04);
        for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
            CHECK_NEAR(run.figure.point[i].y, side.point[i].y, 1e-9);
        }
        run.input.from_front = false;
        run_for(&run, KG_CAMERA_OFF, NULL, 1.0);
        CHECK(difference(&run.figure, &side) < 1e-9);
    }

    /* With a camera at the side: the arm that is held out can be seen, the size stays. */
    options.near_side = KG_RIGHT;
    run_init(&run, 30.0);
    run.input.from_front = true;
    for (int knee = 0; knee <= 100; knee += 50) {
        kg_synthetic_person(knee, knee, &options, ASPECT, image, world);
        world[KG_L_WRIST].z = 0.7;
        run.input.world = world;
        run_for(&run, KG_CAMERA_PERSON, image, 2.0);
        CHECK(run.figure.presence.state == KG_BODY_TRACKING);
        CHECK_NEAR(run.figure.point[KG_L_WRIST].x, 0.7 / 1.36, 0.02);
        CHECK_NEAR(run.figure.point[KG_L_SHOULDER].x, 0.18 / 1.36, 0.01);
        {
            kg_figure2d_view_t view = make_view(300.0, 400.0);
            kg_figure2d_drawing_t drawing;

            kg_figure2d_layout(&run.figure, &view, &drawing);
            CHECK(!drawing.leg[0].known); /* no wrong angle from the shortened legs */
            view.knee_deg[0] = knee;
            kg_figure2d_layout(&run.figure, &view, &drawing);
            CHECK(drawing.leg[0].known && drawing.leg[0].angle_deg == knee);
        }
    }
    run.largest_step = 0.0;
    run.input.from_front = false;
    run_for(&run, KG_CAMERA_PERSON, image, 1.0);
    CHECK(run.figure.presence.state == KG_BODY_TRACKING && run.figure.front < 0.01);
    run.input.from_front = true;
    run_for(&run, KG_CAMERA_PERSON, image, 1.0);
    CHECK(run.largest_step < 0.15);
    CHECK_NEAR(run.figure.point[KG_L_WRIST].x, 0.7 / 1.36, 0.02);

    /* A frame without metres cannot be shown from the front. */
    run.input.world = NULL;
    run_for(&run, KG_CAMERA_PERSON, image, 3.0);
    CHECK(run.figure.presence.state == KG_BODY_REST);
}

static void test_hidden_leg_follows(void)
{
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_figure2d_t held;
    run_t run;

    side_view(80.0, 20.0, image, NULL);
    run_init(&run, 30.0);
    run_for(&run, KG_CAMERA_PERSON, image, 1.5);
    held = run.figure;
    run.largest_step = 0.0;
    for (int i = 0; i < 60; i++) {
        for (int j = KG_R_KNEE; j <= KG_R_FOOT_INDEX; j += 2) {
            image[j].visibility = 0.1;
            image[j].x = 0.2 + 0.5 * (i * 7 % 10) / 10.0; /* the detector guesses */
        }
        run_update(&run, KG_CAMERA_PERSON, image);
        CHECK(run.figure.presence.state == KG_BODY_TRACKING);
        if (i < 14) {
            CHECK(difference(&run.figure, &held) < 0.02);
        }
    }
    CHECK_NEAR(run.figure.point[KG_R_ANKLE].x - run.figure.point[KG_R_HIP].x,
               run.figure.point[KG_L_ANKLE].x - run.figure.point[KG_L_HIP].x, 1e-3);
    CHECK(run.largest_step < 0.05);
}

static void test_other_person_and_bad_numbers(void)
{
    kg_person_options_t options = kg_person_options();
    kg_landmark_t first[KG_LANDMARK_COUNT];
    kg_landmark_t second[KG_LANDMARK_COUNT];
    kg_landmark_t broken[KG_LANDMARK_COUNT];
    kg_figure2d_t held;
    run_t run;

    side_view(60.0, 60.0, first, NULL);
    options.near_side = KG_RIGHT;
    kg_synthetic_person(10.0, 10.0, &options, ASPECT, second, NULL);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        second[i].x = 0.25 + (second[i].x - 0.5) * 0.7;
        second[i].y = 0.5 + (second[i].y - 0.5) * 0.7;
        broken[i] = first[i];
        broken[i].x = i % 2 == 0 ? NAN : INFINITY;
    }
    run_init(&run, 30.0);
    run_for(&run, KG_CAMERA_PERSON, first, 1.5);
    held = run.figure;
    for (int i = 0; i < 60; i++) {
        run_update(&run, KG_CAMERA_PERSON, i % 4 == 0 ? first : i % 4 == 1 ? broken : second);
        CHECK(difference(&run.figure, &held) < 1e-6);
    }
    run.largest_step = 0.0;
    run_for(&run, KG_CAMERA_PERSON, second, 2.0);
    CHECK(run.figure.presence.state == KG_BODY_TRACKING);
    CHECK(run.figure.point[KG_L_FOOT_INDEX].x > run.figure.point[KG_L_HEEL].x);
    CHECK(run.largest_step < 0.12);
    CHECK(run.figure.bend[0] == 1.0);
    /* only a torso at the lower edge */
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        second[i] = first[i];
        second[i].y = first[i].y + (0.95 - first[KG_L_KNEE].y);
    }
    run_init(&run, 30.0);
    run_for(&run, KG_CAMERA_PERSON, second, 2.0);
    CHECK(run.figure.presence.state == KG_BODY_TRACKING);
    CHECK_NEAR(run.figure.point[KG_L_HIP].y, -0.69, 0.05);
    CHECK(run.figure.point[KG_L_ANKLE].y < 0.0);
}

/** In a deep squat the head comes down to the knees; no tag may cover either. */
static void test_tags_keep_off_the_head(void)
{
    static const double sizes[4][2] = { { 370, 262 }, { 562, 347 }, { 704, 422 }, { 1200, 900 } };

    for (int k = 0; k < 4; k++) {
        for (int knee = 0; knee <= 150; knee += 5) {
            kg_figure2d_view_t view = make_view(sizes[k][0], sizes[k][1]);
            kg_landmark_t image[KG_LANDMARK_COUNT];
            kg_figure2d_drawing_t d;
            run_t run;

            side_view(knee, fmax(0.0, knee - 40.0), image, NULL);
            run_init(&run, 30.0);
            run.input.knees_from_encoders = true;
            run.input.knee_deg[0] = view.knee_deg[0] = knee;
            run.input.knee_deg[1] = view.knee_deg[1] = knee - 40.0;
            run_for(&run, KG_CAMERA_PERSON, image, 1.5);
            kg_figure2d_layout(&run.figure, &view, &d);
            for (int s = 0; s < 2; s++) {
                const kg_vec2_t tag = d.leg[s].tag;

                CHECK(fabs(tag.x - d.head.x) >= view.tag.width / 2.0 + d.head_radius
                      || fabs(tag.y - d.head.y) >= view.tag.height / 2.0 + d.head_radius);
                for (int other = 0; other < 2; other++) {
                    const kg_vec2_t at = d.leg[other].knee;

                    CHECK(fabs(tag.x - at.x) > view.tag.width / 2.0
                          || fabs(tag.y - at.y) > view.tag.height / 2.0);
                }
            }
            CHECK(fabs(d.leg[0].tag.x - d.leg[1].tag.x) >= view.tag.width
                  || fabs(d.leg[0].tag.y - d.leg[1].tag.y) >= view.tag.height);
        }
    }
}

static void test_layout_in_every_size(void)
{
    static const double sizes[5][2] = {
        { 260, 220 }, { 220, 260 }, { 400, 300 }, { 1200, 900 }, { 300, 900 }
    };

    for (int k = 0; k < 5; k++) {
        for (int sitting = 0; sitting < 2; sitting++) {
            for (int knee = 0; knee <= 150; knee += 10) {
                kg_figure2d_view_t view = make_view(sizes[k][0], sizes[k][1]);
                kg_figure2d_drawing_t d;
                run_t run;

                run_init(&run, 30.0);
                run.input.sitting = sitting;
                run.input.knees_from_encoders = true;
                run.input.knee_deg[0] = view.knee_deg[0] = knee;
                run.input.knee_deg[1] = view.knee_deg[1] = knee * 0.6;
                view.camera_knee_deg[0] = knee + 5.0;
                run_update(&run, KG_CAMERA_OFF, NULL);
                kg_figure2d_layout(&run.figure, &view, &d);
                for (int s = 0; s < 2; s++) {
                    CHECK(d.leg[s].tag.x >= 23.0 && d.leg[s].tag.x <= view.width - 23.0);
                    CHECK(d.leg[s].tag.y >= 38.0 + 11.0
                          && d.leg[s].tag.y <= d.ground_y - 11.0);
                }
                CHECK(fabs(d.leg[0].tag.x - d.leg[1].tag.x) >= 46.0
                      || fabs(d.leg[0].tag.y - d.leg[1].tag.y) >= 22.0);
                for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
                    CHECK(d.point[i].x >= 0.0 && d.point[i].x <= view.width);
                    CHECK(d.point[i].y >= 0.0 && d.point[i].y <= d.ground_y + 0.1 * d.scale);
                }
                for (int s = 0; s < 4; s++) { /* no tag lies on a knee */
                    const kg_vec2_t tag = d.leg[s / 2].tag;
                    const kg_vec2_t at = d.leg[s % 2].knee;

                    CHECK(fabs(tag.x - at.x) > 23.0 || fabs(tag.y - at.y) > 11.0);
                }
                CHECK(d.leg[0].camera && !d.leg[1].camera);
                CHECK_NEAR(kg_flexion_towards(d.leg[0].hip, d.leg[0].knee, d.leg[0].camera_ankle),
                           fmin(150.0, knee + 5.0), 1e-5);
            }
        }
    }
}

int main(void)
{
    test_rotate();
    test_fit();
    test_shank_and_dragging();
    test_bend_sign();
    test_tags();
    test_protractor();
    test_same_person_as_on_the_phone();
    test_person_options();
    test_lost_and_found();
    test_standing_with_the_sitting_choice();
    test_encoders_drive_the_synthetic_person();
    test_front();
    test_hidden_leg_follows();
    test_other_person_and_bad_numbers();
    test_tags_keep_off_the_head();
    test_layout_in_every_size();
    return kg_test_result("test_figure2d");
}
