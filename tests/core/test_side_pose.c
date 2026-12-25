/**
 * @file test_side_pose.c
 * @brief Tests of the side pose with a synthetic person of known angles.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/side_pose.h"

#include "kg/figure2d.h"
#include "kg/vec3.h"
#include "kg_test.h"

#define PI 3.14159265358979323846
#define ASPECT (16.0 / 9.0)

/* ------------------------------------------------- the synthetic person */

typedef struct {
    kg_side_angles_t angles;
    double yaw_deg;     /**< 0 = looks at the camera, 90 = to the right of the picture */
    double noise_m;     /**< Standard deviation of every coordinate                  */
    double depth_noise; /**< The depth has this many times more noise                */
    double center_x;    /**< Hips in the picture                                     */
    double center_y;
    double size;        /**< Frame heights per metre                                 */
} person_t;

static uint32_t random_state = 1;

static double uniform(void)
{
    random_state = random_state * 1664525u + 1013904223u;
    return (double)(random_state >> 8) / 16777216.0;
}

static double gaussian(void)
{
    return (uniform() + uniform() + uniform() + uniform() - 2.0) * 1.7320508;
}

static person_t standing_person(double yaw_deg)
{
    person_t person = { 0 };

    person.yaw_deg = yaw_deg;
    person.depth_noise = 1.0;
    person.center_x = 0.5;
    person.center_y = 0.5;
    person.size = 0.45;
    return person;
}

/** The figure of a squat: every joint moves, both sides alike. */
static kg_side_angles_t squat(double knee)
{
    const double knees[2] = { knee, knee };

    return kg_side_pose_from_knees(knees, false);
}

/** Point at @p length from @p from; @p deg from straight down, + forwards. */
static kg_vec3_t hang(kg_vec3_t from, double deg, double length)
{
    return kg_vec3(from.x + length * sin(deg * PI / 180.0), from.y - length * cos(deg * PI / 180.0),
                   from.z);
}

/** Body axes: x forwards, y up, z to the person's left. */
static void make_body(const kg_side_angles_t *a, kg_vec3_t p[KG_LANDMARK_COUNT])
{
    const kg_vec3_t pelvis = { 0.0, 0.0, 0.0 };
    const kg_vec3_t neck = hang(pelvis, 180.0 - a->trunk, 0.5);
    const kg_vec3_t head = hang(neck, 180.0 - a->trunk, 0.2);
    const double nod = a->trunk + a->head + 10.0; /* the nose is a little below the ears */

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        p[i] = hang(head, 90.0 - nod, 0.11);
    }
    for (int i = 1; i <= 10; i++) { /* eyes above the line from the ears to the nose, mouth below */
        const double side = i <= 3 || i == 9 ? 0.03 : -0.03;

        if (i != KG_L_EAR && i != KG_R_EAR) {
            p[i] = hang(hang(head, 90.0 - nod, 0.085), 180.0 - nod, i <= 6 ? 0.04 : -0.04);
            p[i].z = side;
        }
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double left = s == KG_LEFT ? 1.0 : -1.0;
        const double shank = a->hip[s] - a->knee[s];
        const double sole = shank + a->ankle[s];
        const kg_vec3_t hip = { 0.0, 0.0, 0.1 * left };

        p[KG_L_EAR + s] = kg_vec3(head.x, head.y, 0.075 * left);
        p[KG_L_SHOULDER + s] = kg_vec3(neck.x, neck.y, 0.18 * left);
        p[KG_L_ELBOW + s] = hang(p[KG_L_SHOULDER + s], a->shoulder[s], 0.28);
        p[KG_L_WRIST + s] = hang(p[KG_L_ELBOW + s], a->shoulder[s] + a->elbow[s], 0.25);
        p[KG_L_HIP + s] = hip;
        p[KG_L_KNEE + s] = hang(hip, a->hip[s], 0.42);
        p[KG_L_ANKLE + s] = hang(p[KG_L_KNEE + s], shank, 0.41);
        p[KG_L_HEEL + s] = hang(hang(p[KG_L_ANKLE + s], sole, 0.05), sole + 90.0, -0.05);
        p[KG_L_FOOT_INDEX + s] = hang(p[KG_L_HEEL + s], sole + 90.0, 0.2);
        for (int finger = 17; finger <= 21; finger += 2) {
            p[finger + s] = hang(p[KG_L_WRIST + s], a->shoulder[s] + a->elbow[s] + a->wrist[s],
                                 finger == 21 ? 0.05 : 0.09);
            p[finger + s].z += finger == 17 ? 0.02 : finger == 19 ? -0.02 : 0.0;
        }
    }
}

typedef struct {
    kg_landmark_t world[KG_LANDMARK_COUNT];
    kg_landmark_t image[KG_LANDMARK_COUNT];
} camera_t;

static void take_picture(const person_t *person, camera_t *out)
{
    const double fx = sin(person->yaw_deg * PI / 180.0);
    const double fz = cos(person->yaw_deg * PI / 180.0);
    kg_vec3_t body[KG_LANDMARK_COUNT];

    make_body(&person->angles, body);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        /* scene: forwards = (fx, 0, fz), left = up x forwards = (fz, 0, -fx) */
        const double x =
            body[i].x * fx + body[i].z * fz + person->noise_m * gaussian();
        const double y = body[i].y + person->noise_m * gaussian();
        const double z = body[i].x * fz - body[i].z * fx
                         + person->noise_m * person->depth_noise * gaussian();

        out->world[i] = (kg_landmark_t){ x, -y, -z, 0.95 };
        out->image[i] = (kg_landmark_t){ person->center_x + x * person->size / ASPECT,
                                         person->center_y - y * person->size,
                                         -z * person->size / ASPECT, 0.95 };
    }
}

static void set_visibility(camera_t *camera, int first, int last, int step, double visibility)
{
    for (int i = first; i <= last; i += step) {
        camera->image[i].visibility = visibility;
        camera->world[i].visibility = visibility;
    }
}

/** Hides a leg and its foot. */
static void hide_leg(camera_t *camera, int side)
{
    set_visibility(camera, KG_L_HIP + side, KG_R_FOOT_INDEX, 2, 0.05);
}

/* ------------------------------------------------------------ the driver */

typedef struct {
    kg_side_pose_t pose;
    kg_side_output_t out;
    double t;
    double fps;
    double largest_step; /**< Largest change of a joint between two updates */
    double worst_speed;  /**< Largest speed relative to the joint's limit    */
    double knee[2];      /**< Encoder angles */
    bool encoders;
} run_t;

#define JOINTS (int)(sizeof(kg_side_angles_t) / sizeof(double))

static const double *joints(const kg_side_angles_t *angles)
{
    return &angles->trunk;
}

/** Knees are number 4 and 5 of kg_side_angles_t. */
static bool is_encoder_knee(const run_t *run, int joint)
{
    return run->encoders && (joint == 4 || joint == 5) && isfinite(run->knee[joint - 4]);
}

static void run_init(run_t *run, double fps)
{
    memset(run, 0, sizeof(*run));
    kg_side_pose_init(&run->pose);
    run->fps = fps;
    run->knee[0] = run->knee[1] = NAN;
    run->t = 100.0;
    run->out = run->pose.out;
}

static void run_update(run_t *run, kg_camera_event_t event, const camera_t *camera)
{
    const kg_side_angles_t before = run->out.angles;
    const bool before_primed = run->pose.primed; /* the first pose is shown at once */
    kg_side_input_t input = kg_side_input(run->t);

    input.camera = event;
    input.aspect = ASPECT;
    input.world = camera != NULL ? camera->world : NULL;
    input.image = camera != NULL ? camera->image : NULL;
    input.knee_deg[0] = run->knee[0];
    input.knee_deg[1] = run->knee[1];
    input.knees_from_encoders = run->encoders;
    run->out = kg_side_pose_update(&run->pose, &input);
    for (int i = 0; i < JOINTS; i++) {
        const double value = joints(&run->out.angles)[i];
        const double step = fabs(value - joints(&before)[i]);

        CHECK(isfinite(value));
        if (before_primed && !is_encoder_knee(run, i)) {
            run->largest_step = fmax(run->largest_step, step);
            run->worst_speed =
                fmax(run->worst_speed, step * run->fps / joints(&run->pose.config.speed)[i]);
        }
    }
    run->t += 1.0 / run->fps;
}

static void run_person(run_t *run, const person_t *person, double seconds)
{
    camera_t camera;

    for (int i = 0; i < (int)lround(seconds * run->fps); i++) {
        take_picture(person, &camera);
        run_update(run, KG_CAMERA_PERSON, &camera);
    }
}

static void run_event(run_t *run, kg_camera_event_t event, double seconds)
{
    for (int i = 0; i < (int)lround(seconds * run->fps); i++) {
        run_update(run, event, NULL);
    }
}

/** Largest difference over all joints. */
static double worst_joint(const kg_side_angles_t *a, const kg_side_angles_t *b)
{
    double worst = 0.0;

    for (int i = 0; i < JOINTS; i++) {
        worst = fmax(worst, fabs(joints(a)[i] - joints(b)[i]));
    }
    return worst;
}

static kg_side_angles_t lunge(void)
{
    kg_side_angles_t a = { 0 };

    a.trunk = 12.0;
    a.head = -6.0;
    a.hip[0] = 70.0;
    a.hip[1] = -10.0;
    a.knee[0] = 85.0;
    a.knee[1] = 60.0;
    a.ankle[0] = 15.0;
    a.ankle[1] = -20.0;
    a.shoulder[0] = -25.0;
    a.shoulder[1] = 60.0;
    a.elbow[0] = 40.0;
    a.elbow[1] = 95.0;
    a.wrist[0] = 35.0;
    a.wrist[1] = -20.0;
    return a;
}

/* ----------------------------------------------------------------- tests */

static void test_every_direction_gives_the_same_pose(void)
{
    const kg_side_angles_t poses[3] = { lunge(), squat(100.0), squat(0.0) };

    for (int k = 0; k < 3; k++) {
        for (int yaw = 0; yaw < 360; yaw += 15) {
            person_t person = standing_person(yaw);
            run_t run;

            person.angles = poses[k];
            run_init(&run, 30.0);
            run_person(&run, &person, 1.5);
            CHECK(run.out.state == KG_BODY_TRACKING);
            if (!CHECK(worst_joint(&run.out.angles, &poses[k]) < 0.01)) {
                printf("        pose %d, yaw %d: %.2f deg\n", k, yaw,
                       worst_joint(&run.out.angles, &poses[k]));
            }
            CHECK_NEAR(run.out.camera_knee_deg[0], poses[k].knee[0], 0.01);
            if (yaw >= 30 && yaw <= 150) {
                CHECK(run.out.near_side == KG_RIGHT); /* looks to the right: right side near */
            }
            if (yaw >= 210 && yaw <= 330) {
                CHECK(run.out.near_side == KG_LEFT);
            }
        }
    }
}

static void test_noise(void)
{
    const kg_side_angles_t truth = lunge();
    double worst[2] = { 0.0, 0.0 };
    double step[2] = { 0.0, 0.0 }; /* trunk, hips and knees; head, feet and arms */

    for (int yaw = 0; yaw < 360; yaw += 30) {
        person_t person = standing_person(yaw);
        double sum[JOINTS] = { 0.0 };
        run_t run;

        person.angles = truth;
        person.noise_m = 0.006;
        person.depth_noise = 3.0;
        run_init(&run, 30.0);
        run_person(&run, &person, 1.5);
        for (int i = 0; i < 90; i++) {
            const kg_side_angles_t before = run.out.angles;

            run_person(&run, &person, 1.0 / 30.0);
            for (int j = 0; j < JOINTS; j++) {
                const int small = j == 1 || j >= 6;
                const double value = joints(&run.out.angles)[j];

                step[small] = fmax(step[small], fabs(value - joints(&before)[j]));
                sum[j] += value / 90.0;
            }
        }
        for (int j = 0; j < JOINTS; j++) {
            /* head and hands are only 10 cm long: this noise is up to a fifth of that */
            const int tiny = j == 1 || j >= JOINTS - 2;

            worst[tiny] = fmax(worst[tiny], fabs(sum[j] - joints(&truth)[j]));
        }
    }
    printf("  noise: mean of an angle off by up to %.2f deg (head and hands %.2f), "
           "steps %.1f and %.1f deg\n",
           worst[0], worst[1], step[0], step[1]);
    CHECK(worst[0] < 3.0);
    CHECK(worst[1] < 6.0);
    CHECK(step[0] < 5.0); /* the raw angles jump by 15 to 40 degrees */
    CHECK(step[1] < 12.0);
}

static void test_turning_around(void)
{
    const kg_side_angles_t truth = lunge();
    person_t person = standing_person(0.0);
    double worst = 0.0;
    run_t run;

    person.angles = truth;
    person.noise_m = 0.003;
    run_init(&run, 30.0);
    run_person(&run, &person, 1.5);
    run.largest_step = 0.0;
    for (int i = 0; i < 180; i++) { /* two turns, 120 degrees per second */
        person.yaw_deg += 4.0;
        run_person(&run, &person, 1.0 / 30.0);
        CHECK(run.out.state == KG_BODY_TRACKING);
        worst = fmax(worst, fmax(fabs(run.out.angles.hip[0] - truth.hip[0]),
                                 fabs(run.out.angles.knee[0] - truth.knee[0])));
    }
    printf("  turning: hip and knee off by up to %.2f deg\n", worst);
    CHECK(worst < 8.0);
    CHECK(run.largest_step < 6.0);
}

/** The hips and shoulders change sides for some frames, as detectors do in a side view. */
static void test_never_mirrored(void)
{
    const kg_side_angles_t truth = lunge();
    person_t person = standing_person(90.0);
    camera_t camera;
    run_t run;

    person.angles = truth;
    run_init(&run, 30.0);
    run_person(&run, &person, 1.5);
    for (int i = 0; i < 60; i++) {
        take_picture(&person, &camera);
        if (i % 7 < 3) {
            for (int j = KG_L_SHOULDER; j <= KG_L_HIP; j += 2) { /* with the arms */
                const double left = camera.world[j].z;

                camera.world[j].z = camera.world[j + 1].z;
                camera.world[j + 1].z = left;
            }
        }
        run_update(&run, KG_CAMERA_PERSON, &camera);
        CHECK(worst_joint(&run.out.angles, &truth) < 3.0);
    }
    /* the whole body mirrored for 10 frames: the figure waits */
    person.yaw_deg = -90.0;
    run_person(&run, &person, 0.33);
    CHECK(worst_joint(&run.out.angles, &truth) < 3.0);
    CHECK(run.out.near_side == KG_RIGHT);
    /* and believes it when it stays */
    run_person(&run, &person, 1.5);
    CHECK(worst_joint(&run.out.angles, &truth) < 3.0);
    CHECK(run.out.near_side == KG_LEFT);
    CHECK(run.worst_speed <= 1.0 + 1e-9);
}

static double squat_knee(double t)
{
    return 60.0 - 60.0 * cos(2.0 * PI * 0.8 * t);
}

static void test_frame_rates(void)
{
    double knee[3][16];

    for (int k = 0; k < 3; k++) {
        const double fps = 15.0 * (1 << k);
        person_t person = standing_person(60.0);
        run_t run;

        run_init(&run, fps);
        run_person(&run, &person, 1.2);
        run.worst_speed = 0.0;
        run.largest_step = 0.0;
        for (int i = 0; i < (int)(3.2 * fps); i++) {
            const double t = (i + 1) / fps;

            person.angles = squat(squat_knee(t));
            run_person(&run, &person, 1.0 / fps);
            if ((i + 1) % (3 << k) == 0) { /* every 0.2 s */
                knee[k][(i + 1) / (3 << k) - 1] = run.out.angles.knee[0];
                CHECK(fabs(run.out.angles.knee[0] - squat_knee(t)) < 16.0);
            }
        }
        printf("  squat at %.0f fps: %.0f %% of the highest speed\n", fps,
               100.0 * run.worst_speed);
        CHECK(run.worst_speed < 0.95);
    }
    for (int i = 0; i < 16; i++) {
        CHECK_NEAR(knee[0][i], knee[1][i], 6.0);
        CHECK_NEAR(knee[1][i], knee[2][i], 6.0);
    }
}

static void test_encoder_knees_are_exact(void)
{
    person_t person = standing_person(75.0);
    camera_t camera;
    run_t run;

    person.angles = squat(40.0);
    run_init(&run, 30.0);
    run.encoders = true;
    for (int i = 0; i < 400; i++) {
        kg_camera_event_t event = KG_CAMERA_PERSON;

        run.knee[0] = 45.0 + 40.0 * sin(0.1 * i);
        run.knee[1] = 30.0 + 200.0 * sin(0.5 * i);
        take_picture(&person, &camera);
        if (i < 40 || i > 340) {
            event = KG_CAMERA_OFF;
        } else if (i > 140 && i < 220) {
            event = KG_CAMERA_NO_PERSON;
        }
        run_update(&run, event, event == KG_CAMERA_PERSON ? &camera : NULL);
        CHECK(run.out.angles.knee[0] == run.knee[0]);
        CHECK(run.out.angles.knee[1] == kg_clamp(run.knee[1], -5.0, 160.0));
        CHECK(run.out.state != KG_BODY_TRACKING || run.out.seen[0]);
    }
    CHECK(run.worst_speed <= 1.0 + 1e-9);
}

/** Where the ankle is under the hip, and how the foot stands. */
static void test_plausible_with_encoder_knees(void)
{
    person_t person = standing_person(90.0);
    run_t run;

    person.angles = squat(60.0);
    for (double offset = -15.0; offset <= 15.0; offset += 7.5) {
        double line[2];
        const kg_side_angles_t *a = &run.out.angles;

        run_init(&run, 30.0);
        run.encoders = true;
        run.knee[0] = run.knee[1] = 60.0 + offset;
        run_person(&run, &person, 2.0);
        CHECK_NEAR(run.out.camera_knee_deg[0], 60.0, 0.01);
        /* horizontal distance from hip to ankle, as in the camera's pose */
        line[0] = 0.45 * sin(a->hip[0] * PI / 180.0)
                  + 0.43 * sin((a->hip[0] - a->knee[0]) * PI / 180.0);
        line[1] = 0.45 * sin(person.angles.hip[0] * PI / 180.0)
                  + 0.43 * sin((person.angles.hip[0] - 60.0) * PI / 180.0);
        CHECK_NEAR(line[0], line[1], 0.02);
        CHECK_NEAR(a->hip[0] - a->knee[0] + a->ankle[0], 0.0, 0.01); /* foot flat */
    }
}

static void test_body_states(void)
{
    static const double rates[3] = { 15.0, 30.0, 60.0 };
    const double none[2] = { NAN, NAN };
    const kg_side_angles_t standing = kg_side_pose_from_knees(none, false);

    for (int k = 0; k < 3; k++) {
        person_t person = standing_person(90.0);
        kg_side_angles_t held;
        double lost;
        run_t run;

        person.angles = squat(90.0);
        run_init(&run, rates[k]);
        CHECK(run.out.state == KG_BODY_REST);
        run_event(&run, KG_CAMERA_NO_PERSON, 0.4);
        CHECK(run.out.state == KG_BODY_REST);
        CHECK(worst_joint(&run.out.angles, &standing) == 0.0);
        CHECK(standing.elbow[0] > 5.0 && standing.elbow[0] < 20.0); /* relaxed arms */

        /* found after 0.15 s of good frames, blended in over 0.4 s */
        lost = run.t;
        while (run.out.state == KG_BODY_REST && run.t < lost + 1.0) {
            run_person(&run, &person, 1.0 / run.fps);
        }
        CHECK(run.t - lost >= 0.15);
        CHECK(run.t - lost <= 0.15 + 2.01 / run.fps);
        CHECK(run.out.state == KG_BODY_TRACKING);
        CHECK(fabs(run.out.angles.knee[0]) < 1.0);
        run_person(&run, &person, 0.8);
        CHECK(worst_joint(&run.out.angles, &person.angles) < 0.1);

        /* one lost frame changes nothing */
        run_update(&run, KG_CAMERA_NO_PERSON, NULL);
        CHECK(run.out.state == KG_BODY_TRACKING);
        run_person(&run, &person, 0.3);

        /* lost: not the slightest movement until 0.6 s after the loss */
        run_update(&run, KG_CAMERA_NO_PERSON, NULL);
        lost = run.t - 1.0 / run.fps;
        held = run.out.angles;
        while (run.t - lost < 0.6 - 1e-6) {
            run_update(&run, KG_CAMERA_NO_PERSON, NULL);
            CHECK(run.out.state == (run.t - 1.0 / run.fps - lost < 0.12 - 1e-6 ? KG_BODY_TRACKING
                                                                                : KG_BODY_HOLD));
            CHECK(worst_joint(&run.out.angles, &held) < 1e-9);
        }
        CHECK(!run.out.seen[0]);
        CHECK(isnan(run.out.camera_knee_deg[0]));

        /* then all joints return together */
        run_update(&run, KG_CAMERA_NO_PERSON, NULL);
        CHECK(run.out.state == KG_BODY_RETURN);
        run_event(&run, KG_CAMERA_NO_PERSON, 0.4);
        for (int i = 0; i < JOINTS; i++) {
            /* the same part of the way for every joint; the thighs follow the leg line */
            if (i != 2 && i != 3 && i != 6 && i != 7) {
                const double rest = joints(&standing)[i];

                CHECK_NEAR(joints(&run.out.angles)[i] - rest,
                           (joints(&held)[i] - rest) * run.out.angles.knee[0] / held.knee[0],
                           1e-9);
            }
        }
        CHECK_NEAR(run.out.angles.knee[0], held.knee[0] / 2.0, 8.0);
        run_event(&run, KG_CAMERA_NO_PERSON, 0.5);
        CHECK(run.out.state == KG_BODY_REST);
        CHECK(worst_joint(&run.out.angles, &standing) < 1e-9);
        held = run.out.angles;
        run_event(&run, KG_CAMERA_NO_PERSON, 2.0);
        CHECK(worst_joint(&run.out.angles, &held) == 0.0);

        /* back during HOLD and during RETURN */
        run_person(&run, &person, 1.0);
        run_event(&run, KG_CAMERA_NO_PERSON, 0.4);
        CHECK(run.out.state == KG_BODY_HOLD);
        run_person(&run, &person, 0.4);
        CHECK(run.out.state == KG_BODY_TRACKING);
        run_event(&run, KG_CAMERA_NO_PERSON, 1.0);
        CHECK(run.out.state == KG_BODY_RETURN);
        run_person(&run, &person, 1.0);
        CHECK(run.out.state == KG_BODY_TRACKING);
        CHECK(worst_joint(&run.out.angles, &person.angles) < 0.1);

        /* a camera that hangs is a loss, one that is switched off goes to rest at once */
        run_event(&run, KG_CAMERA_NO_NEW_FRAME, 0.3);
        CHECK(run.out.state == KG_BODY_TRACKING);
        run_event(&run, KG_CAMERA_NO_NEW_FRAME, 0.4);
        CHECK(run.out.state == KG_BODY_HOLD);
        run_person(&run, &person, 1.0);
        run_update(&run, KG_CAMERA_OFF, NULL);
        CHECK(run.out.state == KG_BODY_RETURN);
        run_event(&run, KG_CAMERA_OFF, 0.9);
        CHECK(run.out.state == KG_BODY_REST);
        CHECK(run.worst_speed <= 1.0 + 1e-9);
    }
}

/** Every second update brings a new camera frame. */
static void test_display_faster_than_camera(void)
{
    person_t person = standing_person(90.0);
    camera_t camera;
    run_t run;

    run_init(&run, 60.0);
    for (int i = 0; i < 300; i++) {
        person.angles = squat(squat_knee(run.t));
        take_picture(&person, &camera);
        run_update(&run, i % 3 == 0 ? KG_CAMERA_PERSON : KG_CAMERA_NO_NEW_FRAME, &camera);
        if (i > 80) {
            CHECK(run.out.state == KG_BODY_TRACKING);
            CHECK(fabs(run.out.angles.knee[0] - person.angles.knee[0]) < 30.0);
        }
    }
    CHECK(run.worst_speed <= 1.0 + 1e-9);
}

static void test_hidden_far_leg(void)
{
    person_t person = standing_person(90.0); /* the left leg is the far one */
    kg_side_angles_t held;
    camera_t camera;
    run_t run;

    person.angles = lunge();
    run_init(&run, 30.0);
    run_person(&run, &person, 1.5);
    held = run.out.angles;
    run.largest_step = 0.0;
    for (int i = 0; i < 75; i++) {
        take_picture(&person, &camera);
        hide_leg(&camera, KG_LEFT);
        run_update(&run, KG_CAMERA_PERSON, &camera);
        CHECK(run.out.state == KG_BODY_TRACKING);
        CHECK(run.out.seen[1]);
        if (i < 14) {
            CHECK_NEAR(run.out.angles.knee[0], held.knee[0], 0.01);
            CHECK_NEAR(run.out.angles.hip[0], held.hip[0], 0.01);
        }
    }
    CHECK(!run.out.seen[0]);
    CHECK(isnan(run.out.camera_knee_deg[0]));
    CHECK_NEAR(run.out.angles.knee[0], person.angles.knee[1], 0.1);
    CHECK_NEAR(run.out.angles.hip[0], person.angles.hip[1], 0.1);
    CHECK_NEAR(run.out.angles.ankle[0], person.angles.ankle[1], 0.1);
    CHECK_NEAR(run.out.angles.knee[1], person.angles.knee[1], 0.1);

    /* both legs hidden, only the trunk is seen: the legs stand, nothing is lost */
    for (int i = 0; i < 60; i++) {
        take_picture(&person, &camera);
        hide_leg(&camera, KG_LEFT);
        set_visibility(&camera, KG_R_KNEE, KG_R_FOOT_INDEX, 2, 0.05);
        run_update(&run, KG_CAMERA_PERSON, &camera);
    }
    CHECK(run.out.state == KG_BODY_TRACKING);
    CHECK_NEAR(run.out.angles.knee[0], 0.0, 0.1);
    CHECK_NEAR(run.out.angles.hip[1], 0.0, 0.1);
    CHECK_NEAR(run.out.angles.trunk, person.angles.trunk, 0.1);
    run_person(&run, &person, 1.5);
    CHECK(worst_joint(&run.out.angles, &person.angles) < 0.1);
    CHECK(run.largest_step < 12.0);
}

static void test_hidden_arms_and_visibility(void)
{
    person_t person = standing_person(270.0);
    camera_t camera;
    run_t run;

    person.angles = lunge();
    run_init(&run, 30.0);
    run_person(&run, &person, 1.5);
    for (int i = 0; i < 60; i++) { /* 0.4 is enough for a landmark that is already seen */
        take_picture(&person, &camera);
        set_visibility(&camera, KG_L_ELBOW, KG_L_WRIST, 2, i % 2 == 0 ? 0.95 : 0.4);
        set_visibility(&camera, KG_R_ELBOW, KG_R_WRIST, 2, 0.1);
        run_update(&run, KG_CAMERA_PERSON, &camera);
        CHECK_NEAR(run.out.angles.shoulder[0], person.angles.shoulder[0], 0.1);
    }
    CHECK_NEAR(run.out.angles.elbow[1], person.angles.elbow[0], 0.1);
    /* 0.4 is not enough for a new person */
    run_init(&run, 30.0);
    for (int i = 0; i < 60; i++) {
        take_picture(&person, &camera);
        set_visibility(&camera, 0, KG_LANDMARK_COUNT - 1, 1, 0.4);
        run_update(&run, KG_CAMERA_PERSON, &camera);
        CHECK(run.out.state == KG_BODY_REST);
    }
    /* at the edge of the picture the feet are guesses */
    person = standing_person(90.0);
    person.angles = lunge();
    person.center_y = 0.75;
    run_person(&run, &person, 2.0);
    CHECK(run.out.state == KG_BODY_TRACKING);
    CHECK(!run.out.seen[1]);
}

static void test_dropout_storm(void)
{
    static const double rates[3] = { 15.0, 30.0, 60.0 };

    for (int k = 0; k < 3; k++) {
        for (int with_encoders = 0; with_encoders <= 1; with_encoders++) {
            double encoder_step = 0.0;
            run_t run;

            random_state = 7;
            run_init(&run, rates[k]);
            run.encoders = with_encoders;
            for (int i = 0; i < (int)(40.0 * rates[k]); i++) {
                const double chance = uniform();
                kg_camera_event_t event = KG_CAMERA_PERSON;
                person_t person = standing_person(80.0 + 40.0 * sin(0.3 * run.t));
                double last = run.knee[0];
                camera_t camera;

                person.angles = squat(squat_knee(run.t));
                person.noise_m = 0.02;
                person.depth_noise = 2.5;
                run.knee[0] = run.knee[1] = with_encoders ? squat_knee(run.t) : NAN;
                encoder_step = i > 0 ? fmax(encoder_step, fabs(run.knee[0] - last)) : 0.0;
                take_picture(&person, &camera);
                if (chance < 0.2) {
                    event = KG_CAMERA_NO_PERSON;
                } else if (chance < 0.3) {
                    camera.world[(int)(uniform() * 33.0)].x = NAN;
                    camera.world[(int)(uniform() * 33.0)].y = INFINITY;
                    camera.image[(int)(uniform() * 33.0)].visibility = NAN;
                } else if (chance < 0.45) {
                    hide_leg(&camera, uniform() < 0.5 ? KG_LEFT : KG_RIGHT);
                } else if (chance < 0.5) {
                    person.center_x = 0.2;
                    person.size = 0.3;
                    person.yaw_deg += 180.0;
                    take_picture(&person, &camera);
                } else if (chance < 0.55) {
                    for (int j = 0; j < KG_LANDMARK_COUNT; j++) {
                        camera.world[j].x = gaussian();
                        camera.world[j].y = gaussian();
                        camera.world[j].z = gaussian();
                    }
                }
                run_update(&run, event, &camera);
                CHECK(!with_encoders || run.out.angles.knee[0] == run.knee[0]);
            }
            printf("  storm at %.0f fps%s: largest step %.1f deg, %.0f %% of the limit\n",
                   rates[k], with_encoders ? " with encoders" : "", run.largest_step,
                   100.0 * run.worst_speed);
            CHECK(run.worst_speed <= 1.0 + 1e-9);
            CHECK(run.largest_step <= 450.0 / rates[k] + 1e-9);
        }
    }
}

static void test_second_person(void)
{
    person_t first = standing_person(90.0);
    person_t second = standing_person(80.0);
    run_t run;

    first.angles = lunge();
    second.angles = squat(100.0);
    second.center_x = 0.25;
    run_init(&run, 30.0);
    run_person(&run, &first, 1.5);
    run.largest_step = 0.0;
    /* the detector changes between the two: only the first one counts */
    for (int i = 0; i < 60; i++) {
        run_person(&run, i % 3 == 0 ? &first : &second, 1.0 / 30.0);
        CHECK(worst_joint(&run.out.angles, &first.angles) < 0.1);
    }
    CHECK(run.largest_step < 0.1);
    /* it stays with the second one: accepted after half a second, without a jump */
    run_person(&run, &first, 0.1);
    run_person(&run, &second, 0.45);
    CHECK(worst_joint(&run.out.angles, &first.angles) < 0.1);
    run_person(&run, &second, 1.2);
    CHECK(run.out.state == KG_BODY_TRACKING);
    CHECK(worst_joint(&run.out.angles, &second.angles) < 0.1);
    CHECK(run.largest_step < 16.0);
    /* a person of another size at the same place */
    second.size = 0.28;
    second.angles = lunge();
    run_person(&run, &second, 0.4);
    CHECK_NEAR(run.out.angles.knee[0], 100.0, 0.1);
}

static void test_bad_numbers(void)
{
    person_t person = standing_person(90.0);
    camera_t camera;
    kg_side_angles_t held;
    run_t run;

    person.angles = lunge();
    run_init(&run, 30.0);
    run_person(&run, &person, 1.5);
    held = run.out.angles;
    for (int i = 0; i < 12; i++) {
        take_picture(&person, &camera);
        for (int j = 0; j < KG_LANDMARK_COUNT; j++) {
            camera.world[j].x = j % 2 == 0 ? NAN : INFINITY;
        }
        run_update(&run, KG_CAMERA_PERSON, &camera);
        CHECK(worst_joint(&run.out.angles, &held) < 1e-9);
    }
    CHECK(run.out.state == KG_BODY_HOLD);
    /* a person made of matches is not a person */
    run_init(&run, 30.0);
    for (int i = 0; i < 60; i++) {
        take_picture(&person, &camera);
        for (int j = 0; j < KG_LANDMARK_COUNT; j++) {
            camera.world[j].x *= 0.2;
            camera.world[j].y *= 0.2;
            camera.world[j].z *= 0.2;
        }
        run_update(&run, KG_CAMERA_PERSON, &camera);
        CHECK(run.out.state == KG_BODY_REST);
    }
    /* time that is not a number, stands still or runs backwards */
    run_person(&run, &person, 1.5);
    held = run.out.angles;
    run.t = NAN;
    run_update(&run, KG_CAMERA_NO_NEW_FRAME, NULL);
    CHECK(worst_joint(&run.out.angles, &held) < 1e-9);
    run.t = 5.0;
    run_person(&run, &person, 0.5);
    CHECK(run.out.state == KG_BODY_TRACKING);
    CHECK(worst_joint(&run.out.angles, &held) < 0.1);
    /* PERSON without landmarks */
    run_update(&run, KG_CAMERA_PERSON, NULL);
    CHECK(worst_joint(&run.out.angles, &held) < 0.1);
}

static void test_without_world_or_image(void)
{
    const kg_side_angles_t truth = squat(80.0);

    for (int k = 0; k < 2; k++) {
        person_t person = standing_person(90.0);
        run_t run;

        person.angles = truth;
        run_init(&run, 30.0);
        for (int i = 0; i < 45; i++) {
            kg_side_input_t input = kg_side_input(run.t);
            camera_t camera;

            take_picture(&person, &camera);
            input.camera = KG_CAMERA_PERSON;
            input.aspect = ASPECT;
            input.world = k == 0 ? camera.world : NULL;
            input.image = k == 1 ? camera.image : NULL;
            run.out = kg_side_pose_update(&run.pose, &input);
            run.t += 1.0 / 30.0;
        }
        CHECK(run.out.state == KG_BODY_TRACKING);
        CHECK(worst_joint(&run.out.angles, &truth) < 0.1);
    }
}

static void test_encoders_without_a_camera(void)
{
    run_t run;

    run_init(&run, 30.0);
    run.encoders = true;
    for (int i = 0; i <= 120; i += 2) {
        const kg_side_angles_t *a = &run.out.angles;
        double ankle_x;
        double shoulder_x;

        run.knee[0] = run.knee[1] = i;
        run_update(&run, KG_CAMERA_OFF, NULL);
        CHECK(run.out.state == KG_BODY_REST);
        /* foot flat, hip behind the foot, shoulders above it */
        CHECK_NEAR(a->hip[0] - a->knee[0] + a->ankle[0], 0.0, 1e-9);
        ankle_x = 0.45 * sin(a->hip[0] * PI / 180.0)
                  + 0.43 * sin((a->hip[0] - a->knee[0]) * PI / 180.0);
        shoulder_x = 0.5 * sin(a->trunk * PI / 180.0);
        CHECK(ankle_x >= -1e-9);
        CHECK(shoulder_x > ankle_x - 0.06 && shoulder_x < ankle_x + 0.2);
        CHECK(a->ankle[0] < 40.0);
    }
    /* one leg lifted: the other one carries the body, which stays upright */
    run.knee[0] = 90.0;
    run.knee[1] = 0.0;
    run_event(&run, KG_CAMERA_OFF, 1.0);
    CHECK_NEAR(run.out.angles.trunk, 0.0, 1e-9);
    CHECK_NEAR(run.out.angles.hip[1], 0.0, 1e-9);

    /* sitting: a change of the posture is blended, the encoder knee stays exact */
    kg_side_pose_set_sitting(&run.pose, true);
    run.largest_step = 0.0;
    run_event(&run, KG_CAMERA_OFF, 0.2);
    CHECK(run.out.state == KG_BODY_RETURN);
    CHECK(run.out.angles.knee[0] == 90.0);
    run_event(&run, KG_CAMERA_OFF, 1.0);
    CHECK(run.out.state == KG_BODY_REST);
    CHECK(run.largest_step < 8.0);
    for (int i = 90; i >= 0; i--) {
        run.knee[0] = i;
        run_update(&run, KG_CAMERA_OFF, NULL);
        CHECK(run.out.angles.knee[0] == i);
        CHECK_NEAR(run.out.angles.hip[0], 90.0, 1e-9);
        CHECK_NEAR(run.out.angles.ankle[0], 0.0, 1e-9);
        CHECK_NEAR(run.out.angles.trunk, 0.0, 1e-9);
    }
    /* the encoders go away: everything moves to the seated resting pose */
    run.encoders = false;
    run.knee[0] = run.knee[1] = NAN;
    run.largest_step = 0.0;
    run_event(&run, KG_CAMERA_OFF, 1.0);
    CHECK(run.out.state == KG_BODY_REST);
    CHECK_NEAR(run.out.angles.knee[0], 90.0, 1e-9);
    CHECK_NEAR(run.out.angles.hip[1], 90.0, 1e-9);
    CHECK(run.largest_step < 8.0);
    kg_side_pose_reset(&run.pose);
    CHECK_NEAR(run.pose.out.angles.knee[0], 90.0, 1e-9);
}

static void test_lost_while_the_encoders_run(void)
{
    person_t person = standing_person(100.0);
    run_t run;

    person.angles = squat(70.0);
    run_init(&run, 30.0);
    run.encoders = true;
    run.knee[0] = run.knee[1] = 70.0;
    run_person(&run, &person, 1.5);
    run_event(&run, KG_CAMERA_NO_PERSON, 3.0);
    CHECK(run.out.state == KG_BODY_REST);
    CHECK(worst_joint(&run.out.angles, &person.angles) < 0.01); /* the same squat */
    CHECK(run.largest_step < 3.0);
    /* the knee source changes while the camera runs */
    run_person(&run, &person, 1.5);
    run.knee[0] = run.knee[1] = 40.0;
    run_person(&run, &person, 1.0);
    run.largest_step = 0.0;
    run.encoders = false;
    run_person(&run, &person, 1.0);
    CHECK_NEAR(run.out.angles.knee[0], 70.0, 0.1);
    CHECK(run.largest_step < 5.0);
}

/* ------------------------------------------- both figures against the input */

#define SYNC_JOINTS 9
#define SYNC_MAX 400

static const char *const SYNC_NAME[SYNC_JOINTS] = { "trunk",    "head",  "hip",   "knee", "ankle",
                                                    "shoulder", "elbow", "wrist", "foot" };

/** Trunk, head and the joints of the near side, foot = sole against the floor. */
static void near_joints(const kg_side_angles_t *a, int s, double out[SYNC_JOINTS])
{
    out[0] = a->trunk;
    out[1] = a->head;
    out[2] = a->hip[s];
    out[3] = a->knee[s];
    out[4] = a->ankle[s];
    out[5] = a->shoulder[s];
    out[6] = a->elbow[s];
    out[7] = a->wrist[s];
    out[8] = a->hip[s] - a->knee[s] + a->ankle[s];
}

/** Angle of a line of the 2D figure from straight down, + forwards. */
static double line_deg(kg_vec2_t from, kg_vec2_t to, double facing)
{
    return atan2(facing * (to.x - from.x), to.y - from.y) * 180.0 / PI;
}

/** The joints as they are drawn by the 2D figure, for a person seen from the side. */
static void drawn_joints(const kg_figure2d_drawing_t *drawing, int s, double facing,
                         double out[SYNC_JOINTS])
{
    const kg_vec2_t *p = drawing->point;
    const kg_leg_drawing_t *leg = &drawing->leg[s];
    const kg_vec2_t fingers = { (p[19 + s].x + p[17 + s].x) / 2, (p[19 + s].y + p[17 + s].y) / 2 };
    const double trunk =
        fmod(540.0 - line_deg(p[KG_L_HIP + s], p[KG_L_SHOULDER + s], facing), 360.0);
    const double thigh = line_deg(p[KG_L_HIP + s], p[KG_L_KNEE + s], facing);
    const double shank = line_deg(leg->knee, leg->ankle, facing);
    const double upper = line_deg(p[KG_L_SHOULDER + s], p[KG_L_ELBOW + s], facing);
    const double fore = line_deg(p[KG_L_ELBOW + s], p[KG_L_WRIST + s], facing);
    const double hand = line_deg(p[KG_L_WRIST + s], fingers, facing);

    out[0] = trunk > 180.0 ? trunk - 360.0 : trunk;
    out[1] = 90.0 - line_deg(p[KG_L_EAR + s], p[KG_NOSE], facing) - 10.0 - out[0];
    out[2] = thigh;
    out[3] = thigh - shank;
    out[8] = line_deg(leg->heel, leg->toe, facing) - 90.0;
    out[4] = out[8] - shank;
    out[5] = upper;
    out[6] = fore - upper;
    out[7] = hand - fore;
}

/** Delay in seconds that fits @p shown best to @p truth, from their 1 Hz parts. */
static double delay_of(const double *truth, const double *shown, int count, double fps)
{
    double part[4] = { 0.0 };
    double lag;

    for (int i = 0; i < count; i++) {
        const double phase = 2.0 * PI * i / fps;

        part[0] += truth[i] * cos(phase);
        part[1] += truth[i] * sin(phase);
        part[2] += shown[i] * cos(phase);
        part[3] += shown[i] * sin(phase);
    }
    lag = atan2(part[3], part[2]) - atan2(part[1], part[0]);
    return remainder(lag, 2.0 * PI) / (2.0 * PI);
}

/** Every joint moves once per second, each with its own phase. */
static kg_side_angles_t dance(double t)
{
    kg_side_angles_t a = { 0 };
    const double w = 2.0 * PI * t;

    a.trunk = 15.0 + 12.0 * sin(w);
    a.head = 10.0 * sin(w + 1.0);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        a.hip[s] = 35.0 - 30.0 * cos(w);
        a.knee[s] = 50.0 - 40.0 * cos(w);
        a.ankle[s] = 5.0 + 15.0 * sin(w + 0.5);
        a.shoulder[s] = 40.0 + 35.0 * sin(w + 2.0);
        a.elbow[s] = 60.0 + 35.0 * sin(w + 3.0);
        a.wrist[s] = 5.0 + 20.0 * sin(w + 4.0);
    }
    return a;
}

/** One second of getting used to the person, then five to compare. */
static void compare_figures(double yaw, bool encoders)
{
    static double truth[SYNC_JOINTS][SYNC_MAX];
    static double side[SYNC_JOINTS][SYNC_MAX];
    static double flat[SYNC_JOINTS][SYNC_MAX];
    const double fps = 30.0;
    const int warm_up = 60;
    const int near = yaw > 180.0 ? KG_LEFT : KG_RIGHT;
    const bool from_the_side = yaw == 90.0 || yaw == 270.0; /* the 2D figure shows the angles */
    person_t person = standing_person(yaw);
    kg_figure2d_t figure;
    kg_figure2d_input_t input = { 0 };
    kg_figure2d_view_t view = { 400.0, 400.0, 0.0, { 46.0, 22.0 }, 26.0, 14.0, { NAN, NAN },
                                { NAN, NAN } };
    kg_figure2d_drawing_t drawing;
    run_t run;

    person.center_y = 0.45;
    run_init(&run, fps);
    run.encoders = encoders;
    kg_figure2d_init(&figure);
    input.camera = KG_CAMERA_PERSON;
    input.aspect = ASPECT;
    input.knees_from_encoders = encoders;
    for (int i = 0; i < warm_up + 150; i++) {
        double joint[SYNC_JOINTS];
        camera_t camera;

        person.angles = dance(i / fps);
        take_picture(&person, &camera);
        run.knee[0] = run.knee[1] = person.angles.knee[0];
        input.t = run.t;
        input.image = camera.image;
        input.knee_deg[0] = input.knee_deg[1] = person.angles.knee[0];
        run_update(&run, KG_CAMERA_PERSON, &camera);
        kg_figure2d_update(&figure, &input);
        CHECK(run.out.state == figure.presence.state);
        if (i >= warm_up) {
            near_joints(&person.angles, near, joint);
            for (int j = 0; j < SYNC_JOINTS; j++) {
                truth[j][i - warm_up] = joint[j];
            }
            near_joints(&run.out.angles, near, joint);
            for (int j = 0; j < SYNC_JOINTS; j++) {
                side[j][i - warm_up] = joint[j];
            }
            view.knee_deg[near] = encoders ? person.angles.knee[near] : NAN;
            kg_figure2d_layout(&figure, &view, &drawing);
            drawn_joints(&drawing, near, yaw > 180.0 ? -1.0 : 1.0, joint);
            for (int j = 0; j < SYNC_JOINTS; j++) {
                flat[j][i - warm_up] = joint[j];
            }
        }
    }
    if (!from_the_side) {
        printf("  1 Hz, turned by %.0f degrees: delay of the side pose in ms\n   ", yaw);
        for (int j = 0; j < SYNC_JOINTS; j++) {
            const double delay = delay_of(truth[j], side[j], 150, fps);

            printf(" %s %.0f", SYNC_NAME[j], 1000.0 * delay);
            CHECK(delay < 0.08 && delay > -0.005);
        }
        printf("\n");
        return;
    }
    printf("  1 Hz, looking to the %s%s: delay of the side pose and the 2D figure in ms,\n"
           "    largest difference between them in degrees\n",
           near == KG_LEFT ? "left" : "right", encoders ? ", encoder knees" : "");
    for (int j = 0; j < SYNC_JOINTS; j++) {
        const double delay[2] = { delay_of(truth[j], side[j], 150, fps),
                                  delay_of(truth[j], flat[j], 150, fps) };
        double apart = 0.0;

        for (int i = 0; i < 150; i++) {
            apart = fmax(apart, fabs(side[j][i] - flat[j][i]));
        }
        printf("    %-9s %4.0f %4.0f   %4.1f\n", SYNC_NAME[j], 1000.0 * delay[0],
               1000.0 * delay[1], apart);
        CHECK(delay[0] < 0.08 && delay[0] > -0.005);
        CHECK(delay[1] < 0.08 && delay[1] > -0.005);
        CHECK(apart < 5.0);
    }
}

static void test_figures_move_together(void)
{
    compare_figures(270.0, false);
    compare_figures(90.0, false);
    compare_figures(90.0, true); /* the rest of the body follows the camera all the same */
    compare_figures(45.0, false);
    compare_figures(0.0, false);
}

/** Both figures must hold, return and find the person at the same moment. */
static void test_figures_have_the_same_state(void)
{
    static const double rates[3] = { 15.0, 30.0, 60.0 };
    int changes = 0;

    for (int k = 0; k < 3; k++) {
        kg_figure2d_input_t input = { 0 };
        kg_figure2d_t figure;
        double event_end = 0.0;
        int event = 0;
        run_t run;

        random_state = 11;
        run_init(&run, rates[k]);
        kg_figure2d_init(&figure);
        input.aspect = ASPECT;
        input.knee_deg[0] = input.knee_deg[1] = NAN;
        for (int i = 0; i < (int)(120.0 * rates[k]); i++) {
            const double time = i / rates[k];
            person_t person = standing_person(90.0);
            kg_body_state_t before = run.out.state;
            camera_t camera;

            if (time >= event_end) { /* something new every 0.05 to 2.5 s */
                event = (int)(uniform() * 8.0);
                event_end = time + 0.05 + uniform() * uniform() * 2.45;
            }
            person.angles = dance(time * 0.5);
            person.noise_m = 0.004;
            if (event == 5) { /* half of the body is outside */
                person.center_x = 0.0;
            } else if (event == 6) { /* somebody else */
                person.center_x = 0.75;
                person.size = 0.3;
            }
            take_picture(&person, &camera);
            if (event == 2) { /* only the legs */
                set_visibility(&camera, 0, KG_R_SHOULDER, 1, 0.1);
            } else if (event == 3) { /* only the upper body */
                set_visibility(&camera, KG_L_KNEE, KG_R_FOOT_INDEX, 1, 0.1);
            } else if (event == 4) {
                set_visibility(&camera, 0, KG_LANDMARK_COUNT - 1, 1, 0.2);
            }
            input.t = run.t;
            input.camera = event == 1   ? KG_CAMERA_NO_PERSON
                           : event == 7 ? KG_CAMERA_NO_NEW_FRAME
                                        : KG_CAMERA_PERSON;
            input.image = camera.image;
            run_update(&run, input.camera, &camera);
            kg_figure2d_update(&figure, &input);
            changes += run.out.state != before;
            if (!CHECK(run.out.state == figure.presence.state)) {
                printf("        %.0f fps, %.2f s, event %d: %d and %d\n", rates[k], time, event,
                       run.out.state, figure.presence.state);
            }
        }
    }
    printf("  both figures changed their state %d times together\n", changes);
    CHECK(changes > 100);
}

int main(void)
{
    test_every_direction_gives_the_same_pose();
    test_noise();
    test_turning_around();
    test_never_mirrored();
    test_frame_rates();
    test_encoder_knees_are_exact();
    test_plausible_with_encoder_knees();
    test_body_states();
    test_display_faster_than_camera();
    test_hidden_far_leg();
    test_hidden_arms_and_visibility();
    test_dropout_storm();
    test_second_person();
    test_bad_numbers();
    test_without_world_or_image();
    test_encoders_without_a_camera();
    test_lost_while_the_encoders_run();
    test_figures_move_together();
    test_figures_have_the_same_state();
    return kg_test_result("test_side_pose");
}
