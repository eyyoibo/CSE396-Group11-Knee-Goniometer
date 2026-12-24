/**
 * @file body_motion.c
 * @brief Camera landmarks to a stable skeleton (see kg/body_motion.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/body_motion.h"

#include <math.h>
#include <stddef.h>

#define FRAME_MARGIN 0.02 /* closer to the edge of the picture counts as outside */
#define EASE_TAU_S 0.45   /* 99 % of the way to the rest pose after about 2 s     */
#define MIN_CUTOFF_HZ 1.6 /* smoothing of a joint that is (nearly) still          */
#define BETA 6.0          /* how fast the cutoff opens up with the speed, per m   */
#define D_CUTOFF_HZ 1.0
#define ROOT_TAU_S 0.12
#define ROOT_DEAD_BAND_M 0.03 /* less sideways movement is detector jitter        */
#define GROUND_TAU_S 0.12
#define MIN_DT_S 1e-3
#define MAX_DT_S 0.5 /* a longer gap between frames is treated as this long       */

/* Person height over its height in the picture, for frames without world landmarks. */
#define METRES_PER_FRAME_HEIGHT (1.7 / 0.9)

/* The eyes and the mouth follow the nose, the fingers their wrist. */
#define NOSE_REST { 0.0, 0.62, 0.09 }
#define L_WRIST_REST { 0.24, -0.06, 0.0 }
#define R_WRIST_REST { -0.24, -0.06, 0.0 }

static const kg_vec3_t REST_POSE[KG_LANDMARK_COUNT] = {
    [KG_NOSE] = NOSE_REST,
    [1] = NOSE_REST,
    [2] = NOSE_REST,
    [3] = NOSE_REST,
    [4] = NOSE_REST,
    [5] = NOSE_REST,
    [6] = NOSE_REST,
    [KG_L_EAR] = { 0.08, 0.62, 0.0 },
    [KG_R_EAR] = { -0.08, 0.62, 0.0 },
    [9] = NOSE_REST,
    [10] = NOSE_REST,
    [KG_L_SHOULDER] = { 0.19, 0.50, 0.0 },
    [KG_R_SHOULDER] = { -0.19, 0.50, 0.0 },
    [KG_L_ELBOW] = { 0.22, 0.20, 0.0 },
    [KG_R_ELBOW] = { -0.22, 0.20, 0.0 },
    [KG_L_WRIST] = L_WRIST_REST,
    [KG_R_WRIST] = R_WRIST_REST,
    [17] = L_WRIST_REST,
    [18] = R_WRIST_REST,
    [19] = L_WRIST_REST,
    [20] = R_WRIST_REST,
    [21] = L_WRIST_REST,
    [22] = R_WRIST_REST,
    [KG_L_HIP] = { 0.09, 0.0, 0.0 },
    [KG_R_HIP] = { -0.09, 0.0, 0.0 },
    [KG_L_KNEE] = { 0.09, -0.44, 0.0 },
    [KG_R_KNEE] = { -0.09, -0.44, 0.0 },
    [KG_L_ANKLE] = { 0.09, -0.86, 0.0 },
    [KG_R_ANKLE] = { -0.09, -0.86, 0.0 },
    [KG_L_HEEL] = { 0.09, -0.90, -0.05 },
    [KG_R_HEEL] = { -0.09, -0.90, -0.05 },
    [KG_L_FOOT_INDEX] = { 0.09, -0.90, 0.14 },
    [KG_R_FOOT_INDEX] = { -0.09, -0.90, 0.14 },
};

static const kg_vec3_t DOWN = { 0.0, -1.0, 0.0 };
static const kg_vec3_t LEFTWARDS = { 1.0, 0.0, 0.0 };

/* ----------------------------------------------------------------- helpers */

bool kg_visibility_gate(bool seen, double visibility, double on, double off)
{
    return visibility >= (seen ? off : on);
}

kg_vec3_t kg_to_scene(kg_vec3_t world)
{
    return kg_vec3(world.x, -world.y, -world.z);
}

kg_vec3_t kg_ease_towards(kg_vec3_t current, kg_vec3_t target, double dt, double tau_s)
{
    double weight = 1.0 - exp(-dt / tau_s);

    return kg_vec3_add(current, kg_vec3_scale(kg_vec3_sub(target, current), weight));
}

const kg_vec3_t *kg_rest_pose(void)
{
    return REST_POSE;
}

/** Rodrigues rotation of @p v about the unit vector @p axis. */
static kg_vec3_t rotate_about(kg_vec3_t v, kg_vec3_t axis, double deg)
{
    double c = cos(deg * KG_RAD_PER_DEG);
    double s = sin(deg * KG_RAD_PER_DEG);

    return kg_vec3_add(
        kg_vec3_add(kg_vec3_scale(v, c), kg_vec3_scale(kg_vec3_cross(axis, v), s)),
        kg_vec3_scale(axis, kg_vec3_dot(axis, v) * (1.0 - c)));
}

/* -------------------------------------------------- the knee as a hinge */

double kg_knee_flexion_deg(kg_vec3_t hip, kg_vec3_t knee, kg_vec3_t ankle)
{
    return kg_vec3_angle_deg(kg_vec3_unit(kg_vec3_sub(knee, hip), DOWN),
                             kg_vec3_unit(kg_vec3_sub(ankle, knee), DOWN));
}

/** Unit axis about which a growing angle folds the shank backwards. */
static kg_vec3_t hinge_axis(kg_vec3_t thigh, kg_vec3_t shank)
{
    kg_vec3_t axis = kg_vec3_cross(thigh, shank);

    if (kg_vec3_length(axis) < 1e-6) {
        return LEFTWARDS; /* straight leg: the body's left-right axis */
    }
    axis = kg_vec3_unit(axis, LEFTWARDS);
    return axis.x < 0.0 ? kg_vec3_scale(axis, -1.0) : axis;
}

void kg_set_knee_flexion(kg_vec3_t *points, kg_side_t side, double deg)
{
    const kg_vec3_t knee = points[KG_L_KNEE + side];
    const kg_vec3_t ankle = points[KG_L_ANKLE + side];
    const kg_vec3_t shank_vector = kg_vec3_sub(ankle, knee);
    const kg_vec3_t thigh = kg_vec3_unit(kg_vec3_sub(knee, points[KG_L_HIP + side]), DOWN);
    const kg_vec3_t shank = kg_vec3_unit(shank_vector, thigh);
    const int foot[2] = { KG_L_HEEL + side, KG_L_FOOT_INDEX + side };
    kg_vec3_t new_shank;
    kg_vec3_t new_ankle;
    kg_vec3_t turn_axis;
    double turn;

    new_shank = rotate_about(thigh, hinge_axis(thigh, shank), kg_clamp(deg, 0.0, KG_MAX_KNEE_DEG));
    new_shank = kg_vec3_unit(new_shank, DOWN);
    new_ankle = kg_vec3_add(knee, kg_vec3_scale(new_shank, kg_vec3_length(shank_vector)));

    /* The foot turns by the angle between the old and the new shank. */
    turn_axis = kg_vec3_cross(shank, new_shank);
    turn = kg_vec3_length(turn_axis) > 1e-9 ? kg_vec3_angle_deg(shank, new_shank) : 0.0;
    turn_axis = kg_vec3_unit(turn_axis, LEFTWARDS);
    for (int i = 0; i < 2; i++) {
        kg_vec3_t from_ankle = kg_vec3_sub(points[foot[i]], ankle);

        points[foot[i]] = kg_vec3_add(new_ankle, rotate_about(from_ankle, turn_axis, turn));
    }
    points[KG_L_ANKLE + side] = new_ankle;
}

/* ------------------------------------------------------------- the tracker */

void kg_body_motion_init(kg_body_motion_t *motion, bool knees_from_encoders)
{
    motion->knees_from_encoders = knees_from_encoders;
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        for (int k = 0; k < 3; k++) {
            kg_one_euro_init(&motion->joint[i].filter[k], MIN_CUTOFF_HZ, BETA, D_CUTOFF_HZ,
                             KG_ONE_EURO_RESTART);
        }
    }
    kg_body_motion_reset(motion);
}

static void reset_filters(kg_motion_joint_t *joint)
{
    for (int k = 0; k < 3; k++) {
        kg_one_euro_reset(&joint->filter[k]);
    }
}

void kg_body_motion_reset(kg_body_motion_t *motion)
{
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        kg_motion_joint_t *joint = &motion->joint[i];

        joint->point = REST_POSE[i];
        joint->gate = false;
        joint->lost = true;
        joint->lost_since = 0.0;
        reset_filters(joint);
    }
    motion->primed = false;
    motion->t = 0.0;
    motion->root_x = 0.0;
    motion->ground_ready = false;
    motion->ground = 0.0;
}

static bool is_inside_frame(const kg_landmark_t *image)
{
    return image->x >= FRAME_MARGIN && image->x <= 1.0 - FRAME_MARGIN && image->y >= FRAME_MARGIN
           && image->y <= 1.0 - FRAME_MARGIN;
}

/** World position of a landmark, estimated from the picture without world landmarks. */
static kg_vec3_t world_position(const kg_landmark_t *image, const kg_landmark_t *world,
                                double aspect, int i)
{
    double hips_x;
    double hips_y;

    if (world != NULL) {
        return kg_vec3(world[i].x, world[i].y, world[i].z);
    }
    hips_x = (image[KG_L_HIP].x + image[KG_R_HIP].x) / 2.0;
    hips_y = (image[KG_L_HIP].y + image[KG_R_HIP].y) / 2.0;
    return kg_vec3((image[i].x - hips_x) * aspect * METRES_PER_FRAME_HEIGHT,
                   (image[i].y - hips_y) * METRES_PER_FRAME_HEIGHT,
                   image[i].z * aspect * METRES_PER_FRAME_HEIGHT);
}

static void follow(kg_motion_joint_t *joint, kg_vec3_t target, double dt)
{
    joint->lost = false;
    joint->point.x = kg_one_euro_update_dt(&joint->filter[0], target.x, dt);
    joint->point.y = kg_one_euro_update_dt(&joint->filter[1], target.y, dt);
    joint->point.z = kg_one_euro_update_dt(&joint->filter[2], target.z, dt);
}

static void hold_or_rest(kg_motion_joint_t *joint, kg_vec3_t rest, double t, double dt)
{
    if (!joint->lost) {
        joint->lost = true;
        joint->lost_since = t;
    }
    if (t - joint->lost_since > KG_MOTION_HOLD_S) {
        joint->point = kg_ease_towards(joint->point, rest, dt, EASE_TAU_S);
        reset_filters(joint);
    }
}

/** Moves the figure sideways with the person in the picture. */
static void update_root(kg_body_motion_t *motion, const kg_vec3_t *points,
                        const kg_landmark_t *image, double aspect, double dt)
{
    double torso_m;
    double torso_image;
    double target;
    double error;

    if (!motion->joint[KG_L_HIP].gate || !motion->joint[KG_R_HIP].gate) {
        return;
    }
    torso_m = kg_vec3_length(kg_vec3_sub(points[KG_L_SHOULDER], points[KG_L_HIP]));
    torso_image = fabs(image[KG_L_SHOULDER].y - image[KG_L_HIP].y);
    if (!(torso_m > 1e-3) || !(torso_image > 1e-3)) {
        return;
    }
    /* The picture is not mirrored: a person who faces the camera has their left
     * on the right of the image, so image x grows towards the scene's +x. */
    target = ((image[KG_L_HIP].x + image[KG_R_HIP].x) / 2.0 - 0.5) * aspect * torso_m
             / torso_image;
    /* The hips of a standing person wobble by a few centimetres in the picture.
     * The figure follows minus the dead band, so it starts without a jump. */
    error = target - motion->root_x;
    if (isfinite(error) && fabs(error) > ROOT_DEAD_BAND_M) {
        motion->root_x +=
            (error - copysign(ROOT_DEAD_BAND_M, error)) * (1.0 - exp(-dt / ROOT_TAU_S));
    }
}

/** Raises the figure so that its lowest foot stands on the floor. */
static void update_ground(kg_body_motion_t *motion, const kg_vec3_t *points, double dt)
{
    double lowest = points[KG_L_ANKLE].y;

    for (int i = KG_R_ANKLE; i <= KG_R_FOOT_INDEX; i++) {
        lowest = points[i].y < lowest ? points[i].y : lowest;
    }
    if (!motion->ground_ready) {
        motion->ground_ready = true;
        motion->ground = -lowest;
    } else {
        motion->ground += (-lowest - motion->ground) * (1.0 - exp(-dt / GROUND_TAU_S));
    }
}

static kg_motion_state_t motion_state(const bool *seen, bool person)
{
    if (!person) {
        return KG_MOTION_RESTING;
    }
    for (int i = KG_L_HIP; i <= KG_R_ANKLE; i++) {
        if (!seen[i]) {
            return KG_MOTION_HOLDING;
        }
    }
    return KG_MOTION_TRACKING;
}

void kg_body_motion_update(kg_body_motion_t *motion, double t, const kg_landmark_t *image,
                           const kg_landmark_t *world, double aspect, double left_knee_deg,
                           double right_knee_deg, kg_body_frame_t *out)
{
    const double knee_deg[2] = { left_knee_deg, right_knee_deg };
    const bool person = image != NULL;
    double dt = motion->primed ? kg_clamp(t - motion->t, MIN_DT_S, MAX_DT_S) : MAX_DT_S;

    motion->primed = true;
    motion->t = t;
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        kg_motion_joint_t *joint = &motion->joint[i];
        kg_vec3_t target = { 0.0, 0.0, 0.0 };

        joint->gate = person
                      && kg_visibility_gate(joint->gate, image[i].visibility, KG_VISIBILITY_ON,
                                            KG_VISIBILITY_OFF);
        out->seen[i] = joint->gate && is_inside_frame(&image[i]);
        if (out->seen[i]) {
            target = kg_to_scene(world_position(image, world, aspect, i));
            /* a joint without a position is treated like a hidden one */
            out->seen[i] = isfinite(target.x) && isfinite(target.y) && isfinite(target.z);
        }
        if (out->seen[i]) {
            follow(joint, target, dt);
        } else {
            hold_or_rest(joint, REST_POSE[i], t, dt);
        }
        out->point[i] = joint->point;
    }
    for (int side = KG_LEFT; motion->knees_from_encoders && side <= KG_RIGHT; side++) {
        if (isfinite(knee_deg[side])) {
            kg_set_knee_flexion(out->point, (kg_side_t)side, knee_deg[side]);
        }
    }
    if (person) {
        update_root(motion, out->point, image, aspect, dt);
    }
    update_ground(motion, out->point, dt);
    out->root = kg_vec3(motion->root_x, motion->ground, 0.0);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out->point[i].y += motion->ground;
    }
    out->state = motion_state(out->seen, person);
}

/* ---------------------------------------- landmarks without a camera */

/** Puts the thigh of a leg horizontal, with the shank straight in front of it. */
static void sit_down(kg_vec3_t *points, kg_side_t side)
{
    const kg_vec3_t hip = points[KG_L_HIP + side];
    const double thigh = hip.y - points[KG_L_KNEE + side].y;
    const double shank = points[KG_L_KNEE + side].y - points[KG_L_ANKLE + side].y;
    const kg_vec3_t ankle = kg_vec3(hip.x, hip.y, hip.z + thigh + shank);

    points[KG_L_KNEE + side] = kg_vec3(hip.x, hip.y, hip.z + thigh);
    points[KG_L_ANKLE + side] = ankle;
    points[KG_L_HEEL + side] = kg_vec3_add(ankle, kg_vec3(0.0, -0.04, -0.05));
    points[KG_L_FOOT_INDEX + side] = kg_vec3_add(ankle, kg_vec3(0.0, -0.04, 0.14));
}

void kg_synthetic_world_landmarks(double left_knee_deg, double right_knee_deg, bool sitting,
                                  kg_landmark_t out[KG_LANDMARK_COUNT])
{
    kg_vec3_t points[KG_LANDMARK_COUNT];

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        points[i] = REST_POSE[i];
    }
    if (sitting) {
        sit_down(points, KG_LEFT);
        sit_down(points, KG_RIGHT);
    }
    kg_set_knee_flexion(points, KG_LEFT, left_knee_deg);
    kg_set_knee_flexion(points, KG_RIGHT, right_knee_deg);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = (kg_landmark_t){ points[i].x, -points[i].y, -points[i].z, 0.95 };
    }
}

void kg_image_landmarks_from_world(const kg_landmark_t world[KG_LANDMARK_COUNT], double aspect,
                                   double frame_heights_per_metre,
                                   kg_landmark_t out[KG_LANDMARK_COUNT])
{
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = (kg_landmark_t){ 0.5 + world[i].x * frame_heights_per_metre / aspect,
                                  0.5 + world[i].y * frame_heights_per_metre, 0.0,
                                  world[i].visibility };
    }
}
