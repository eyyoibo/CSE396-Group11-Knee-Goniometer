/**
 * @file test_view3d_rig.c
 * @brief Tests of the posing, the side camera and the places of the labels.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_test.h"
#include "test_view3d_person.h"
#include "view3d/figure_rig.h"
#include "view3d/side_camera.h"

static kg_character_model_t model;
static kg_rig_t rig;

/** Turn of the line a-b against straight down, degrees, + forwards. */
static double forwards_deg(kg_vec3_t a, kg_vec3_t b)
{
    return atan2(b.z - a.z, a.y - b.y) * KG_DEG_PER_RAD;
}

static double knee_deg(const kg_rig_pose_t *pose, int side)
{
    return forwards_deg(pose->joint[KG_JOINT_THIGH_L + side], pose->joint[KG_JOINT_SHANK_L + side])
           - forwards_deg(pose->joint[KG_JOINT_SHANK_L + side],
                          pose->joint[KG_JOINT_FOOT_L + side]);
}

/** Lean of the line from the hips to where the shoulders are with hanging arms. */
static double back_deg(const kg_vec3_t *joint, double chest_turn)
{
    const kg_vec3_t hips = kg_vec3_add(joint[KG_JOINT_THIGH_L], joint[KG_JOINT_THIGH_R]);
    const kg_vec3_t arm = kg_vec3_sub(rig.bind[KG_JOINT_UPPER_ARM_L], rig.bind[KG_JOINT_CHEST]);
    const double y = joint[KG_JOINT_CHEST].y + cos(chest_turn) * arm.y - sin(chest_turn) * arm.z;
    const double z = joint[KG_JOINT_CHEST].z + sin(chest_turn) * arm.y + cos(chest_turn) * arm.z;

    return atan2(z - hips.z / 2.0, y - hips.y / 2.0) * KG_DEG_PER_RAD;
}

static kg_vec3_t drawn(const kg_rig_pose_t *pose, const kg_model_vertex_t *vertex)
{
    float skin[KG_JOINT_COUNT][4];

    kg_rig_skin(&rig, pose, skin);
    return kg_rig_vertex((const float(*)[4])skin, (const float(*)[2])pose->tension, vertex);
}

/** Lowest point of the drawn surface that belongs to the legs. */
static double lowest_leg(const kg_rig_pose_t *pose)
{
    float skin[KG_JOINT_COUNT][4];
    double low = INFINITY;

    kg_rig_skin(&rig, pose, skin);
    for (int i = 0; i < model.vertex_count; i++) {
        const int joint = model.vertex[i].joint[0];

        if (joint >= KG_JOINT_THIGH_L && joint <= KG_JOINT_TOE_R) {
            low = fmin(low, kg_rig_vertex((const float(*)[4])skin, (const float(*)[2])pose->tension,
                                          &model.vertex[i]).y);
        }
    }
    return low;
}

/** How far the drawn surface is outside the picture (or, negative, inside). */
static double outside(const kg_rig_pose_t *pose, const kg_side_camera_t *camera)
{
    float skin[KG_JOINT_COUNT][4];
    double worst = -INFINITY;

    kg_rig_skin(&rig, pose, skin);
    for (int i = 0; i < model.vertex_count; i++) {
        const kg_picture_point_t p =
            kg_side_camera_project(camera, kg_rig_vertex((const float(*)[4])skin,
                                                         (const float(*)[2])pose->tension,
                                                         &model.vertex[i]));

        worst = fmax(worst, fmax(fmax(-p.x, p.x - camera->width),
                                 fmax(-p.y, p.y - camera->height)));
    }
    return worst;
}

/** A pose with planted feet: from standing (0) to a deep squat (1). */
static kg_side_angles_t squat(double depth)
{
    kg_side_angles_t angles;

    memset(&angles, 0, sizeof(angles));
    angles.trunk = 38.0 * depth;
    angles.head = -20.0 * depth;
    for (int side = 0; side < 2; side++) {
        angles.hip[side] = 105.0 * depth;
        angles.knee[side] = 130.0 * depth;
        angles.ankle[side] = 25.0 * depth;
        angles.shoulder[side] = 70.0 * depth;
        angles.elbow[side] = 15.0 * depth;
    }
    return angles;
}

static double between(uint32_t *random, double low, double high)
{
    *random = *random * 1664525u + 1013904223u;
    return low + (high - low) * (*random >> 8) / 16777215.0;
}

static void test_angles(void)
{
    kg_rig_pose_t pose;
    kg_side_angles_t angles;
    uint32_t random = 7;
    double worst = 0.0;

    for (int run = 0; run < 400; run++) {
        double foot;

        memset(&angles, 0, sizeof(angles));
        angles.trunk = between(&random, -15.0, 80.0);
        for (int side = 0; side < 2; side++) {
            angles.hip[side] = between(&random, -30.0, 120.0);
            angles.knee[side] = between(&random, -5.0, 160.0);
            angles.ankle[side] = between(&random, -40.0, 30.0);
            angles.shoulder[side] = between(&random, -40.0, 170.0);
            angles.elbow[side] = between(&random, 0.0, 140.0);
            angles.wrist[side] = between(&random, -60.0, 70.0);
        }
        kg_rig_pose(&rig, &angles, run % 3 == 0 ? 1.0 : 0.0, &pose);
        for (int side = 0; side < 2; side++) {
            const kg_vec3_t hip = pose.joint[KG_JOINT_THIGH_L + side];
            const kg_vec3_t knee = pose.joint[KG_JOINT_SHANK_L + side];

            worst = fmax(worst, fabs(remainder(knee_deg(&pose, side) - angles.knee[side], 360.0)));
            worst = fmax(worst, fabs(forwards_deg(hip, knee) - angles.hip[side]));
            /* The foot is flat when hip - knee + ankle is 0. */
            foot = -pose.turn[KG_JOINT_FOOT_L + side] * KG_DEG_PER_RAD;
            worst = fmax(worst, fabs(foot - (angles.hip[side] - angles.knee[side]
                                             + angles.ankle[side])));
            CHECK_NEAR(kg_vec3_length(kg_vec3_sub(knee, hip)),
                       kg_vec3_length(kg_vec3_sub(rig.bind[KG_JOINT_SHANK_L + side],
                                                  rig.bind[KG_JOINT_THIGH_L + side])), 1e-9);
        }
        worst = fmax(worst, fabs(back_deg(pose.joint, pose.turn[KG_JOINT_CHEST])
                                 - back_deg(rig.bind, 0.0) - angles.trunk));
    }
    printf("  largest error of an angle: %.2g degrees\n", worst);
    CHECK(worst < 0.01);

    /* Another knee angle leaves everything else as it was. */
    angles = squat(0.6);
    kg_rig_pose(&rig, &angles, 0.0, &pose);
    {
        kg_rig_pose_t camera = pose;

        kg_rig_bend_knee(&rig, &camera, KG_RIGHT, 40.0);
        CHECK_NEAR(knee_deg(&camera, KG_RIGHT), 40.0, 1e-9);
        CHECK_NEAR(knee_deg(&camera, KG_LEFT), angles.knee[0], 1e-9);
        kg_rig_bend_knee(&rig, &camera, KG_RIGHT, angles.knee[1]);
        CHECK_NEAR(camera.joint[KG_JOINT_TOE_R].z, pose.joint[KG_JOINT_TOE_R].z, 1e-9);
        CHECK_NEAR(camera.joint[KG_JOINT_TOE_R].y, pose.joint[KG_JOINT_TOE_R].y, 1e-9);
    }
}

/**
 * Turn of the drawn surface of a joint, degrees, + = "up" goes forwards: from two points that
 * are moved like vertices on the graphics card.
 */
static double drawn_turn(const kg_rig_pose_t *pose, int joint)
{
    kg_model_vertex_t vertex;
    kg_vec3_t a;
    kg_vec3_t b;

    memset(&vertex, 0, sizeof(vertex));
    vertex.joint[0] = (uint8_t)joint;
    vertex.weight[0] = 255;
    vertex.position[1] = (float)rig.bind[joint].y;
    vertex.position[2] = (float)rig.bind[joint].z;
    a = drawn(pose, &vertex);
    /* sideways only a raised arm moves, and only towards the body */
    CHECK_NEAR(a.y, pose->joint[joint].y, 1e-5);
    CHECK_NEAR(a.z, pose->joint[joint].z, 1e-5);
    CHECK(joint >= KG_JOINT_UPPER_ARM_L || fabs(a.x) < 1e-5);
    CHECK(fabs(a.x) <= KG_GIRDLE_IN + KG_CAP_IN + 1e-5);
    vertex.position[1] += 1.0f;
    b = drawn(pose, &vertex);
    return atan2(b.z - a.z, b.y - a.y) * KG_DEG_PER_RAD;
}

/** Every angle of the pose arrives at its joint, in the right direction and at its side only. */
static void test_drawn_joints(void)
{
    uint32_t random = 99;
    double worst = 0.0;

    for (int run = 0; run < 200; run++) {
        kg_side_angles_t a;
        kg_rig_pose_t pose;

        memset(&a, 0, sizeof(a));
        a.trunk = between(&random, -10.0, 60.0);
        a.head = between(&random, -30.0, 30.0);
        for (int side = 0; side < 2; side++) {
            a.hip[side] = between(&random, -20.0, 110.0);
            a.knee[side] = between(&random, 0.0, 140.0);
            a.ankle[side] = between(&random, -30.0, 25.0);
            a.shoulder[side] = between(&random, -30.0, 120.0);
            a.elbow[side] = between(&random, 0.0, 120.0);
            a.wrist[side] = between(&random, -60.0, 70.0);
        }
        kg_rig_pose(&rig, &a, 0.0, &pose);
        worst = fmax(worst, fabs(drawn_turn(&pose, KG_JOINT_HEAD) - a.trunk - a.head));
        for (int side = 0; side < 2; side++) {
            /* What each joint adds to the one above it; the bind pose of the leg is no line. */
            const double wanted[][3] = {
                { KG_JOINT_SHANK_L, KG_JOINT_THIGH_L,
                  a.knee[side] + (rig.thigh_tilt[side] - rig.shank_tilt[side]) * KG_DEG_PER_RAD },
                { KG_JOINT_FOOT_L, KG_JOINT_SHANK_L,
                  -a.ankle[side] + rig.shank_tilt[side] * KG_DEG_PER_RAD },
                { KG_JOINT_TOE_L, KG_JOINT_FOOT_L, 0.0 },
                { KG_JOINT_FOREARM_L, KG_JOINT_UPPER_ARM_L, -a.elbow[side] },
                { KG_JOINT_HAND_L, KG_JOINT_FOREARM_L, -a.wrist[side] },
            };

            for (size_t i = 0; i < sizeof(wanted) / sizeof(wanted[0]); i++) {
                const double turn = drawn_turn(&pose, (int)wanted[i][0] + side)
                                    - drawn_turn(&pose, (int)wanted[i][1] + side);

                worst = fmax(worst, fabs(remainder(turn - wanted[i][2], 360.0)));
            }
            worst = fmax(worst, fabs(drawn_turn(&pose, KG_JOINT_UPPER_ARM_L + side)
                                     + a.shoulder[side]));
            worst = fmax(worst, fabs(drawn_turn(&pose, KG_JOINT_THIGH_L + side) + a.hip[side]
                                     + rig.thigh_tilt[side] * KG_DEG_PER_RAD));
        }
    }
    printf("  largest error of a drawn joint: %.2g degrees\n", worst);
    CHECK(worst < 0.01);

    /* The hand of a hanging arm: towards the palm is forwards, and nothing else moves. */
    {
        kg_side_angles_t a;
        kg_rig_pose_t rest;
        kg_rig_pose_t bent;

        memset(&a, 0, sizeof(a));
        kg_rig_pose(&rig, &a, 0.0, &rest);
        a.wrist[KG_RIGHT] = 50.0;
        kg_rig_pose(&rig, &a, 0.0, &bent);
        CHECK_NEAR(drawn_turn(&bent, KG_JOINT_HAND_R), -50.0, 0.01); /* fingers, below, forwards */
        CHECK_NEAR(drawn_turn(&bent, KG_JOINT_HAND_L), 0.0, 1e-9);
        CHECK(memcmp(bent.joint, rest.joint, sizeof(rest.joint)) == 0);
    }
}

static void test_not_finite(void)
{
    kg_rig_pose_t pose;
    kg_rig_pose_t rest;
    kg_side_angles_t angles;
    double *values = (double *)&angles;

    memset(&angles, 0, sizeof(angles));
    kg_rig_pose(&rig, &angles, 0.0, &rest);
    for (size_t i = 0; i < sizeof(angles) / sizeof(double); i++) {
        values[i] = i % 3 == 0 ? NAN : (i % 3 == 1 ? INFINITY : -INFINITY);
    }
    kg_rig_pose(&rig, &angles, 0.0, &pose);
    CHECK(memcmp(&pose, &rest, sizeof(pose)) == 0);
    for (size_t i = 0; i < sizeof(angles) / sizeof(double); i++) {
        values[i] = i % 2 == 0 ? 1e9 : -1e9;
    }
    kg_rig_pose(&rig, &angles, 0.5, &pose);
    for (int j = 0; j < KG_JOINT_COUNT; j++) {
        CHECK(isfinite(kg_vec3_length(pose.joint[j])) && kg_vec3_length(pose.joint[j]) < 5.0);
    }
}

/** 200 poses: the lowest foot on the floor, nothing jumps, everything in the picture. */
static void test_floor_and_picture(void)
{
    static const double sizes[][2] = {
        { 260, 220 }, { 460, 560 }, { 1200, 900 }, { 260, 900 }, { 1600, 240 }
    };
    double floor_error = 0.0;
    double margin = -INFINITY;
    double jump = 0.0;
    kg_side_camera_t before[5];

    for (int run = 0; run < 200; run++) {
        const double t = run / 199.0;
        const double wave = 0.5 - 0.5 * cos(4.0 * 3.14159265358979 * t);
        kg_side_angles_t angles = squat(wave);
        kg_rig_pose_t pose;

        const double turn = abs(run % 80 - 40) / 40.0; /* the camera goes to the front and back */

        /* From two legs to a lunge and a raised knee, arms up to the front. */
        angles.hip[0] += 45.0 * t;
        angles.knee[0] += 20.0 * t;
        angles.ankle[1] -= 25.0 * t;
        angles.shoulder[0] += 100.0 * t;
        kg_rig_pose(&rig, &angles, 0.0, &pose);
        floor_error = fmax(floor_error, fabs(lowest_leg(&pose)));
        for (int s = 0; s < 5; s++) {
            kg_side_camera_t camera;

            kg_side_camera_init(&camera, &rig, &pose, run % 2 ? KG_LEFT : KG_RIGHT, turn, 0.0, 1.0,
                                sizes[s][0], sizes[s][1]);
            margin = fmax(margin, outside(&pose, &camera) / camera.height);
            if (run > 0) {
                jump = fmax(jump, fabs(hypot(camera.eye.x, camera.eye.z)
                                           / hypot(before[s].eye.x, before[s].eye.z) - 1.0));
            }
            before[s] = camera;
        }
    }
    printf("  floor error %.2g m, nearest to the edge %.3f of the height, camera step %.1f %%\n",
           floor_error, -margin, 100.0 * jump);
    CHECK(floor_error < 0.003);
    CHECK(margin < -0.005);
    CHECK(jump < 0.12); /* the distance; the side changes with every pose */

    /* The distance is the same for a standing and a squatting person. */
    {
        kg_rig_pose_t standing;
        kg_rig_pose_t deep;
        const kg_side_angles_t up = squat(0.0);
        const kg_side_angles_t down = squat(1.0);
        kg_side_camera_t a;
        kg_side_camera_t b;

        kg_rig_pose(&rig, &up, 0.0, &standing);
        kg_rig_pose(&rig, &down, 0.0, &deep);
        kg_side_camera_init(&a, &rig, &standing, KG_RIGHT, 0.0, 0.0, 1.0, 460, 560);
        kg_side_camera_init(&b, &rig, &deep, KG_RIGHT, 0.0, 0.0, 1.0, 460, 560);
        CHECK_NEAR(a.eye.x, b.eye.x, 1e-9);
        CHECK_NEAR(a.eye.y, b.eye.y, 1e-9);
        CHECK(a.eye.x < -3.0); /* on the right side of the person */
        /* The feet stay where they are. */
        CHECK_NEAR(deep.joint[KG_JOINT_FOOT_L].z, standing.joint[KG_JOINT_FOOT_L].z, 1e-9);
        CHECK(deep.joint[KG_JOINT_PELVIS].z < standing.joint[KG_JOINT_PELVIS].z - 0.15);
    }
}

static void test_sitting(void)
{
    kg_side_angles_t angles;
    kg_rig_pose_t pose;
    kg_side_camera_t camera;
    double last_y = NAN;

    memset(&angles, 0, sizeof(angles));
    for (int i = 0; i < 2; i++) {
        angles.hip[i] = 90.0;
    }
    /* Knees from straight to 110 degrees: the pelvis does not move. */
    for (int knee = 0; knee <= 110; knee += 5) {
        angles.knee[0] = knee;
        angles.knee[1] = 90.0;
        angles.ankle[0] = fmax(0.0, knee - 90.0); /* the foot stays level */
        kg_rig_pose(&rig, &angles, 1.0, &pose);
        CHECK_NEAR(pose.joint[KG_JOINT_PELVIS].y, isnan(last_y) ? pose.joint[0].y : last_y, 0.003);
        CHECK_NEAR(pose.joint[KG_JOINT_PELVIS].z, 0.0, 0.003);
        CHECK(lowest_leg(&pose) > -0.001);
        CHECK(pose.stool_height > 0.3 && pose.stool_height < 0.6);
        kg_side_camera_init(&camera, &rig, &pose, KG_LEFT, knee / 110.0, 1.0, 1.0, 300, 700);
        CHECK(outside(&pose, &camera) < 0.0);
        last_y = pose.joint[KG_JOINT_PELVIS].y;
    }

    /* Getting up: no jump, and at the end the person stands in front of the stool. */
    for (int i = 0; i <= 200; i++) {
        const double part = 1.0 - i / 200.0;
        kg_rig_pose_t now;

        for (int side = 0; side < 2; side++) {
            angles.hip[side] = 90.0 * part;
            angles.knee[side] = 90.0 * part + 40.0 * part * (1.0 - part);
            angles.ankle[side] = angles.knee[side] - angles.hip[side];
        }
        angles.trunk = 140.0 * part * (1.0 - part);
        kg_rig_pose(&rig, &angles, 1.0, &now);
        if (i > 0) {
            CHECK(kg_vec3_length(kg_vec3_sub(now.joint[0], pose.joint[0])) < 0.03);
            CHECK(fabs(now.stool_height - pose.stool_height) < 0.03);
        }
        CHECK(lowest_leg(&now) > -0.001);
        pose = now;
    }
    CHECK_NEAR(lowest_leg(&pose), 0.0, 0.001);
    CHECK(pose.joint[KG_JOINT_FOOT_L].z > KG_STOOL_RADIUS);
}

static void test_camera(void)
{
    const kg_side_angles_t angles = squat(0.3);
    kg_rig_pose_t pose;

    kg_rig_pose(&rig, &angles, 0.0, &pose);
    for (int side = 0; side < 2; side++) {
        kg_side_camera_t camera;
        kg_side_camera_t closer;
        float m[16];
        const kg_vec3_t near_knee = pose.joint[KG_JOINT_SHANK_L + side];
        const kg_vec3_t far_knee = pose.joint[KG_JOINT_SHANK_L + 1 - side];
        const kg_vec3_t toe = pose.joint[KG_JOINT_TOE_L + side];
        kg_picture_point_t knee;

        kg_side_camera_init(&camera, &rig, &pose, (kg_side_t)side, 0.0, 0.0, 1.0, 640, 480);
        knee = kg_side_camera_project(&camera, near_knee);
        CHECK(knee.scale > kg_side_camera_project(&camera, far_knee).scale);
        /* With the right leg near, the person looks to the right. */
        CHECK((kg_side_camera_project(&camera, toe).x
               > kg_side_camera_project(&camera, pose.joint[KG_JOINT_FOOT_L + side]).x)
              == (side == KG_RIGHT));
        CHECK_NEAR(asin(-camera.ahead.y) * KG_DEG_PER_RAD, 3.0, 1.0);

        /* From the front, whichever side was near: the left knee on the right. */
        {
            kg_side_camera_t front;

            kg_side_camera_init(&front, &rig, &pose, (kg_side_t)side, 1.0, 0.0, 1.0, 640, 480);
            CHECK(kg_side_camera_project(&front, pose.joint[KG_JOINT_SHANK_L]).x
                  > kg_side_camera_project(&front, pose.joint[KG_JOINT_SHANK_R]).x + 10.0);
            CHECK(front.eye.z > 3.0 && fabs(front.eye.x) < 1e-9);
        }

        /* The matrix of the graphics card says the same. */
        kg_side_camera_matrix(&camera, m);
        {
            const double p[4] = { near_knee.x, near_knee.y, near_knee.z, 1.0 };
            double clip[4] = { 0.0, 0.0, 0.0, 0.0 };

            for (int row = 0; row < 4; row++) {
                for (int column = 0; column < 4; column++) {
                    clip[row] += m[4 * column + row] * p[column];
                }
            }
            CHECK_NEAR((0.5 + 0.5 * clip[0] / clip[3]) * 640, knee.x, 0.01);
            CHECK_NEAR((0.5 - 0.5 * clip[1] / clip[3]) * 480, knee.y, 0.01);
            CHECK(fabs(clip[2] / clip[3]) < 1.0);
        }

        /* Zoom: the knee gets larger and stays in the picture. */
        kg_side_camera_init(&closer, &rig, &pose, (kg_side_t)side, 0.0, 0.0, 99.0, 640, 480);
        CHECK_NEAR(kg_side_camera_project(&closer, near_knee).scale / knee.scale, 3.0, 0.01);
        CHECK(fabs(kg_side_camera_project(&closer, near_knee).x - 320.0) < 200.0);
    }
}

static bool overlap(const kg_label_box_t *a, const kg_label_box_t *b)
{
    return a->x < b->x + b->width && b->x < a->x + a->width && a->y < b->y + b->height
           && b->y < a->y + a->height;
}

/** Knees that move past each other everywhere, also at the edges of the picture. */
static void test_labels(void)
{
    kg_label_request_t request;
    kg_side_t upper = KG_LEFT;
    kg_label_box_t last[2];
    int exchanges = 0;
    double jump = 0.0;

    memset(last, 0, sizeof(last));
    memset(&request, 0, sizeof(request));
    request.shown[0] = request.shown[1] = true;
    request.label_width = 62.0;
    request.label_height = 24.0;
    request.distance = 40.0;
    request.width = 460.0;
    request.height = 300.0;
    for (int i = 0; i < 40000; i++) {
        const double t = i / 2000.0;
        kg_label_box_t box[2];
        bool exchanged;

        request.towards[0] = (i / 10000) % 2 ? 1.0 : -1.0;
        request.towards[1] = i / 20000 ? -request.towards[0] : request.towards[0];
        request.knee_x[0] = 230.0 + 240.0 * sin(1.31 * t);
        request.knee_y[0] = 150.0 + 160.0 * sin(2.17 * t);
        request.knee_x[1] = 230.0 + 240.0 * sin(1.13 * t + 1.0);
        request.knee_y[1] = 150.0 + 160.0 * sin(1.71 * t + 0.5);
        exchanged = kg_place_labels(&request, &upper, box);
        exchanges += exchanged;
        if (overlap(&box[0], &box[1])) {
            CHECK(!"the labels overlap");
            break;
        }
        for (int side = 0; side < 2; side++) {
            if (box[side].x < 0.0 || box[side].y < 0.0 || box[side].x + 62.0 > 460.0
                || box[side].y + 24.0 > 300.0) {
                CHECK(!"a label leaves the picture");
            }
            if (i % 10000 != 0 && !exchanged) {
                jump = fmax(jump, hypot(box[side].x - last[side].x, box[side].y - last[side].y));
            }
            last[side] = box[side];
        }
    }
    printf("  labels: largest step %.2f px, %d exchanges\n", jump, exchanges);
    CHECK(jump < 8.0);
    CHECK(exchanges > 3 && exchanges < 100);

    /* Knees at the same place that tremble do not make the labels change places. */
    upper = KG_LEFT;
    request.towards[0] = request.towards[1] = 1.0;
    for (int i = 0; i < 100; i++) {
        kg_label_box_t box[2];

        request.knee_x[0] = request.knee_x[1] = 200.0;
        request.knee_y[0] = 150.0 + (i % 2 ? 6.0 : -6.0);
        request.knee_y[1] = 150.0;
        CHECK(!kg_place_labels(&request, &upper, box));
        CHECK(box[0].y < box[1].y);
    }
}

static float tension(const kg_side_angles_t *angles, double sitting, int muscle)
{
    kg_rig_pose_t pose;

    kg_rig_pose(&rig, angles, sitting, &pose);
    for (int i = 0; i < KG_MUSCLE_COUNT; i++) {
        CHECK(pose.tension[i][0] >= -0.5f && pose.tension[i][0] <= 1.0f);
        CHECK(pose.tension[i][1] >= -0.5f && pose.tension[i][1] <= 1.0f);
    }
    return pose.tension[muscle][KG_LEFT];
}

/** The muscles that would work in a real leg are the ones that swell. */
static void test_muscles(void)
{
    kg_side_angles_t angles = squat(0.0);
    kg_model_vertex_t vertex = { 0 };
    kg_rig_pose_t pose;
    kg_vec3_t flat;
    float last;

    CHECK_NEAR(tension(&angles, 0.0, KG_MUSCLE_QUADRICEPS), 0.0, 0.05);
    CHECK_NEAR(tension(&angles, 0.0, KG_MUSCLE_BICEPS), 0.0, 0.05);
    angles = squat(0.6);
    CHECK(tension(&angles, 0.0, KG_MUSCLE_QUADRICEPS) > 0.6f);
    CHECK(tension(&angles, 0.0, KG_MUSCLE_GLUTEUS) < -0.1f);

    /* sitting: nothing to hold until the shank is lifted */
    memset(&angles, 0, sizeof(angles));
    for (int side = 0; side < 2; side++) {
        angles.hip[side] = 90.0;
        angles.knee[side] = 90.0;
    }
    CHECK_NEAR(tension(&angles, 1.0, KG_MUSCLE_QUADRICEPS), 0.0, 0.1);
    angles.knee[KG_LEFT] = 5.0;
    CHECK(tension(&angles, 1.0, KG_MUSCLE_QUADRICEPS) > 0.7f);
    CHECK(tension(&angles, 1.0, KG_MUSCLE_HAMSTRINGS) < -0.2f);

    /* standing on the right leg, the left heel lifted backwards */
    memset(&angles, 0, sizeof(angles));
    angles.knee[KG_LEFT] = 80.0;
    CHECK(tension(&angles, 0.0, KG_MUSCLE_HAMSTRINGS) > 0.7f);
    CHECK(tension(&angles, 0.0, KG_MUSCLE_QUADRICEPS) < 0.2f);

    /* small steps of an angle never make a jump */
    last = tension(&angles, 0.0, KG_MUSCLE_HAMSTRINGS);
    for (double knee = 80.0; knee >= 0.0; knee -= 0.5) {
        angles.knee[KG_LEFT] = knee;
        CHECK_NEAR(tension(&angles, 0.0, KG_MUSCLE_HAMSTRINGS), last, 0.05);
        last = tension(&angles, 0.0, KG_MUSCLE_HAMSTRINGS);
    }

    /* a tense muscle moves its own side outwards, by as much as the file says */
    angles.elbow[KG_LEFT] = 120.0;
    kg_rig_pose(&rig, &angles, 0.0, &pose);
    vertex.weight[0] = 255; /* pelvis, which does not turn here */
    vertex.position[0] = 0.1f;
    vertex.normal[0] = 1.0f;
    flat = drawn(&pose, &vertex);
    vertex.muscle = KG_MUSCLE_BICEPS;
    vertex.swell = 255;
    CHECK_NEAR(drawn(&pose, &vertex).x - flat.x, KG_MODEL_SWELL, 1e-6);
    vertex.position[0] = -0.1f;
    CHECK_NEAR(drawn(&pose, &vertex).x, -0.1, 1e-6);
}

/** A raised arm takes the shoulder up; the arm keeps its length and direction. */
static void test_shoulder(void)
{
    kg_side_angles_t angles = squat(0.0);
    kg_rig_pose_t low;
    kg_rig_pose_t high;

    kg_rig_pose(&rig, &angles, 0.0, &low);
    angles.shoulder[KG_LEFT] = 160.0;
    kg_rig_pose(&rig, &angles, 0.0, &high);
    CHECK_NEAR(high.joint[KG_JOINT_UPPER_ARM_L].y - low.joint[KG_JOINT_UPPER_ARM_L].y, 0.035,
               0.002);
    CHECK_NEAR(high.joint[KG_JOINT_UPPER_ARM_R].y, low.joint[KG_JOINT_UPPER_ARM_R].y, 1e-9);
    CHECK_NEAR(high.joint[KG_JOINT_CHEST].y, low.joint[KG_JOINT_CHEST].y, 1e-9);
    CHECK_NEAR(kg_vec3_length(kg_vec3_sub(high.joint[KG_JOINT_FOREARM_L],
                                          high.joint[KG_JOINT_UPPER_ARM_L])),
               kg_vec3_length(kg_vec3_sub(low.joint[KG_JOINT_FOREARM_L],
                                          low.joint[KG_JOINT_UPPER_ARM_L])),
               1e-9);

    /* seen from the front both shoulders move inwards by the same amount, the cap the most */
    angles.shoulder[KG_RIGHT] = 160.0;
    kg_rig_pose(&rig, &angles, 0.0, &high);
    for (int side = 0; side < 2; side++) {
        const float x = side == KG_LEFT ? 0.2f : -0.2f;
        kg_model_vertex_t cap = { .position = { x, 1.50f, 0.0f }, .weight = { 255 } };
        kg_model_vertex_t arm = { .position = { x, 1.10f, 0.0f }, .weight = { 255 } };

        cap.joint[0] = arm.joint[0] = (uint8_t)(KG_JOINT_UPPER_ARM_L + side);
        CHECK_NEAR(fabs(drawn(&low, &cap).x), 0.2, 1e-6);
        CHECK(fabs(drawn(&high, &arm).x) < 0.2 - 0.8 * KG_GIRDLE_IN);
        CHECK(fabs(drawn(&high, &cap).x) < fabs(drawn(&high, &arm).x) - 0.8 * KG_CAP_IN);
        CHECK(drawn(&high, &cap).x * x > 0.0);
        cap.joint[0] = arm.joint[0] = KG_JOINT_CHEST;
        CHECK_NEAR(fabs(drawn(&high, &cap).x), 0.2, 1e-6);
    }
}

static void test_all(const char *name, const uint8_t *data, size_t size)
{
    char error[200];

    if (!CHECK(kg_character_model_parse(&model, data, size, error, sizeof(error)))) {
        printf("        %s\n", error);
        return;
    }
    kg_rig_init(&rig, &model);
    printf("%s: height %.3f m, seat %.3f m (gap %.3f), "
           "bind tilt of thigh %.1f and shank %.1f degrees\n",
           name, rig.height, rig.seat_height, rig.seat_gap, rig.thigh_tilt[0] * KG_DEG_PER_RAD,
           rig.shank_tilt[0] * KG_DEG_PER_RAD);
    test_angles();
    test_drawn_joints();
    test_not_finite();
    test_floor_and_picture();
    test_sitting();
    test_muscles();
    test_shoulder();
    test_camera();
    kg_character_model_free(&model);
}

int main(void)
{
    person_t person = make_person();
    size_t size = 0;
    uint8_t *data = read_file(KG_DESKTOP_ASSETS "/character.kgm", &size);

    test_all("capsule person", person.data, person.size);
    if (data != NULL) {
        test_all("character.kgm", data, size);
    } else {
        printf("(no character.kgm yet)\n");
    }
    test_labels();
    free(data);
    free(person.data);
    return kg_test_result("view3d_rig");
}
