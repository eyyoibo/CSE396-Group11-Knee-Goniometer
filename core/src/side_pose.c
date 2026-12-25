/**
 * @file side_pose.c
 * @brief The pose of the figure seen from the side (see kg/side_pose.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/side_pose.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "kg/vec3.h"

#define EPS_S 1e-9
#define MAX_STEP_S 0.25 /* a longer gap between two updates counts as this long */

/* Lengths of the figure; only the ratio of thigh and shank matters here. */
#define THIGH 0.45
#define SHANK 0.43

/* Metres of the scene for one height of the picture, without world landmarks. */
#define METRES_PER_FRAME_HEIGHT (1.7 / 0.9)

/* Lengths a body part of an adult or a child can have, metres. */
#define MIN_LEG_M 0.18
#define MAX_LEG_M 0.65
#define MIN_TORSO_M 0.22
#define MAX_TORSO_M 0.85
#define MIN_ARM_M 0.10
#define MAX_ARM_M 0.48
#define MIN_HAND_M 0.03
#define MAX_HAND_M 0.20

/* Landmarks of the left side without a name in kg/body.h; the right side follows. */
#define L_EYE_INNER 1
#define R_EYE_INNER 4
#define L_MOUTH 9
#define L_PINKY 17
#define L_INDEX 19

/* Nobody lets the arms hang completely straight. */
#define RELAXED_ELBOW 12.0

/* A knee that bends the wrong way by more than this: the leg is not understood. */
#define WRONG_WAY_DEG 20.0

static double lerp(double a, double b, double weight)
{
    return a + (b - a) * weight;
}

/* ---------------------------------------------------- is somebody there? */

void kg_presence_init(kg_presence_t *presence)
{
    presence->grace_s = 0.12;
    presence->hold_s = 0.6;
    presence->return_s = 0.8;
    presence->regain_s = 0.15;
    presence->blend_s = 0.4;
    presence->stale_s = 0.4;
    kg_presence_reset(presence);
}

void kg_presence_reset(kg_presence_t *presence)
{
    presence->state = KG_BODY_REST;
    presence->clock = 0.0;
    presence->last_t = NAN;
    presence->last_frame = NAN;
    presence->lost_since = NAN;
    presence->good_since = NAN;
    presence->phase_start = 0.0;
}

double kg_presence_advance(kg_presence_t *presence, double t)
{
    double dt = 0.0;

    if (!isfinite(t)) {
        return 0.0;
    }
    if (isfinite(presence->last_t)) {
        dt = kg_clamp(t - presence->last_t, 0.0, MAX_STEP_S);
    }
    presence->last_t = t;
    presence->clock += dt;
    return dt;
}

/** True once @p seconds have gone by since @p since; false for NaN. */
static bool elapsed(const kg_presence_t *presence, double since, double seconds)
{
    return presence->clock - since >= seconds - EPS_S;
}

static void mark_lost(kg_presence_t *presence)
{
    presence->good_since = NAN;
    if (isnan(presence->lost_since)) {
        presence->lost_since = presence->clock;
    }
}

static void take_frame(kg_presence_t *presence, kg_frame_quality_t frame)
{
    const bool tracking = presence->state == KG_BODY_TRACKING;

    if (frame == KG_FRAME_OFF) {
        presence->last_frame = NAN;
        presence->lost_since = NAN;
        presence->good_since = NAN;
        return;
    }
    if (frame != KG_FRAME_NONE || isnan(presence->last_frame)) {
        presence->last_frame = presence->clock;
    }
    if (frame == KG_FRAME_BAD
        || (frame == KG_FRAME_NONE
            && elapsed(presence, presence->last_frame, presence->stale_s))) {
        mark_lost(presence);
    } else if (frame == KG_FRAME_GOOD || frame == KG_FRAME_FROZEN) {
        if (tracking) {
            presence->lost_since = NAN;
        }
        if (frame == KG_FRAME_GOOD && isnan(presence->good_since)) {
            presence->good_since = presence->clock;
        }
    }
}

static void enter(kg_presence_t *presence, kg_body_state_t state)
{
    presence->state = state;
    presence->phase_start = presence->clock;
}

bool kg_presence_update(kg_presence_t *presence, kg_frame_quality_t frame)
{
    const kg_body_state_t before = presence->state;

    take_frame(presence, frame);
    if (before != KG_BODY_TRACKING && elapsed(presence, presence->good_since, presence->regain_s)) {
        presence->lost_since = NAN;
        enter(presence, KG_BODY_TRACKING);
    } else if (frame == KG_FRAME_OFF
               && (before == KG_BODY_TRACKING || before == KG_BODY_HOLD)) {
        enter(presence, KG_BODY_RETURN);
    } else if (before == KG_BODY_TRACKING
               && elapsed(presence, presence->lost_since, presence->grace_s)) {
        enter(presence, KG_BODY_HOLD);
    } else if (before == KG_BODY_HOLD
               && elapsed(presence, presence->lost_since, presence->hold_s)) {
        enter(presence, KG_BODY_RETURN);
    } else if (before == KG_BODY_RETURN
               && elapsed(presence, presence->phase_start, presence->return_s)) {
        enter(presence, KG_BODY_REST);
    }
    return presence->state != before;
}

void kg_presence_restart_blend(kg_presence_t *presence)
{
    if (presence->state == KG_BODY_REST) {
        presence->state = KG_BODY_RETURN;
    }
    if (presence->state != KG_BODY_HOLD) {
        presence->phase_start = presence->clock;
    }
}

/** 0 to 1 with a soft start and a soft end. */
static double ease(double elapsed_s, double duration_s)
{
    double u = duration_s > 0.0 ? kg_clamp(elapsed_s / duration_s, 0.0, 1.0) : 1.0;

    return u * u * (3.0 - 2.0 * u);
}

double kg_presence_blend(const kg_presence_t *presence)
{
    const double since = presence->clock - presence->phase_start;

    switch (presence->state) {
    case KG_BODY_TRACKING:
        return ease(since, presence->blend_s);
    case KG_BODY_RETURN:
        return ease(since, presence->return_s);
    case KG_BODY_HOLD:
        return 0.0;
    case KG_BODY_REST:
    default:
        return 1.0;
    }
}

/* ------------------------------------------------- angles and parameters */

/** Angle between the thigh and the line from the hip to the ankle. */
static double thigh_to_line_deg(double knee_deg)
{
    const double knee = knee_deg * KG_RAD_PER_DEG;

    return atan2(SHANK * sin(knee), THIGH + SHANK * cos(knee)) * KG_DEG_PER_RAD;
}

/*
 * The legs are filtered and blended as (hip-ankle line, knee, foot to the
 * floor). When the encoder's knee replaces the camera's, the foot therefore
 * stays under the body and flat on the floor.
 */
static void to_params(const kg_side_angles_t *angles, double params[KG_PARAM_COUNT])
{
    params[KG_PARAM_TRUNK] = angles->trunk;
    params[KG_PARAM_HEAD] = angles->head;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        params[KG_PARAM_LINE + s] = angles->hip[s] - thigh_to_line_deg(angles->knee[s]);
        params[KG_PARAM_KNEE + s] = angles->knee[s];
        params[KG_PARAM_FOOT + s] = angles->hip[s] - angles->knee[s] + angles->ankle[s];
        params[KG_PARAM_SHOULDER + s] = angles->shoulder[s];
        params[KG_PARAM_ELBOW + s] = angles->elbow[s];
        params[KG_PARAM_WRIST + s] = angles->wrist[s];
    }
}

/** @param knee_deg The knees to show (they replace those of @p params). */
static kg_side_angles_t to_angles(const double params[KG_PARAM_COUNT], const double knee_deg[2])
{
    kg_side_angles_t angles;

    angles.trunk = params[KG_PARAM_TRUNK];
    angles.head = params[KG_PARAM_HEAD];
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        angles.knee[s] = knee_deg[s];
        angles.hip[s] = params[KG_PARAM_LINE + s] + thigh_to_line_deg(knee_deg[s]);
        angles.ankle[s] = params[KG_PARAM_FOOT + s] - angles.hip[s] + knee_deg[s];
        angles.shoulder[s] = params[KG_PARAM_SHOULDER + s];
        angles.elbow[s] = params[KG_PARAM_ELBOW + s];
        angles.wrist[s] = params[KG_PARAM_WRIST + s];
    }
    return angles;
}

kg_side_angles_t kg_side_pose_from_knees(const double knee_deg[2], bool sitting)
{
    const double rest = sitting ? 90.0 : 0.0;
    kg_side_angles_t angles = { 0 };
    double support;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        double knee = knee_deg[s];

        if (!isfinite(knee) && !sitting) {
            knee = knee_deg[1 - s];
        }
        angles.knee[s] = isfinite(knee) ? kg_clamp(knee, -5.0, 160.0) : rest;
    }
    if (sitting) {
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            angles.hip[s] = 90.0;
            angles.shoulder[s] = 15.0; /* hands on the thighs */
            angles.elbow[s] = 45.0;
        }
        return angles;
    }
    /* The straighter leg carries the body, which leans to stay above that foot. */
    support = kg_clamp(fmin(angles.knee[KG_LEFT], angles.knee[KG_RIGHT]), 0.0, 160.0);
    angles.trunk = 0.4 * fmin(support, 120.0);
    angles.head = -0.6 * angles.trunk;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        angles.ankle[s] = 40.0 * tanh(angles.knee[s] / 100.0);
        angles.hip[s] = angles.knee[s] - angles.ankle[s];
        angles.shoulder[s] = 0.7 * fmin(support, 120.0);
        angles.elbow[s] = RELAXED_ELBOW + 0.08 * fmin(support, 120.0);
    }
    return angles;
}

/* ------------------------------------------------------------- one frame */

/** One camera frame, turned into the scene: x right in the picture, y up, z to the camera. */
typedef struct {
    bool usable[KG_LANDMARK_COUNT];
    kg_vec3_t point[KG_LANDMARK_COUNT];
    bool torso_side[2]; /**< Shoulder and hip of this side are good */
    bool limb[KG_LIMB_COUNT];
    kg_vec3_t face;      /**< Middle of nose, eyes and mouth */
    kg_vec3_t ears;      /**< Middle of the ears that are seen */
    bool both_ears;
    kg_vec3_t knuckles[2]; /**< Middle of index and little finger */
    kg_side_person_t person;
} frame_t;

static bool in_range(double value, double low, double high)
{
    return value >= low && value <= high; /* false for NaN */
}

static double distance(const frame_t *frame, int a, int b)
{
    return kg_vec3_length(kg_vec3_sub(frame->point[b], frame->point[a]));
}

static void read_points(kg_side_pose_t *pose, const kg_side_input_t *input, frame_t *frame)
{
    const kg_side_config_t *config = &pose->config;
    const kg_landmark_t *image = input->image;
    const double k = METRES_PER_FRAME_HEIGHT;
    const double low = config->edge_margin;
    const double high = 1.0 - config->edge_margin;

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        const double visibility = image != NULL ? image[i].visibility : input->world[i].visibility;
        kg_vec3_t p;

        pose->gate[i] =
            visibility >= (pose->gate[i] ? config->visibility_off : config->visibility_on);
        if (input->world != NULL) {
            p = kg_vec3(input->world[i].x, -input->world[i].y, -input->world[i].z);
        } else {
            p = kg_vec3(image[i].x * input->aspect * k, -image[i].y * k,
                        -image[i].z * input->aspect * k);
        }
        frame->point[i] = p;
        frame->usable[i] = pose->gate[i] && isfinite(p.x) && isfinite(p.y) && isfinite(p.z)
                           && (image == NULL
                               || (in_range(image[i].x, low, high)
                                   && in_range(image[i].y, low, high)));
    }
}

static kg_vec3_t middle(kg_vec3_t a, kg_vec3_t b)
{
    return kg_vec3_scale(kg_vec3_add(a, b), 0.5);
}

/**
 * Face and ears. The middle of the six eye points and the mouth lies as high as
 * the nose, so using them too makes the head steadier without tilting it.
 */
static void find_head(frame_t *frame)
{
    const bool *ok = frame->usable;
    const bool left = ok[KG_L_EAR];
    const bool right = ok[KG_R_EAR];
    kg_vec3_t eyes = { 0.0, 0.0, 0.0 };
    bool complete = ok[L_MOUTH] && ok[L_MOUTH + 1];

    for (int i = L_EYE_INNER; i < R_EYE_INNER + 3; i++) {
        complete = complete && ok[i];
        eyes = kg_vec3_add(eyes, kg_vec3_scale(frame->point[i], 1.0 / 6.0));
    }
    frame->face = frame->point[KG_NOSE];
    if (complete) {
        frame->face = middle(
            frame->face, middle(eyes, middle(frame->point[L_MOUTH], frame->point[L_MOUTH + 1])));
    }
    frame->both_ears = left && right;
    frame->ears = middle(frame->point[left ? KG_L_EAR : KG_R_EAR],
                         frame->point[right ? KG_R_EAR : KG_L_EAR]);
    frame->limb[KG_LIMB_HEAD] = ok[KG_NOSE] && (left || right);
}

/** Decides from visibility and lengths which body parts can be used. */
static void check_limbs(frame_t *frame)
{
    const bool *ok = frame->usable;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double thigh = distance(frame, KG_L_HIP + s, KG_L_KNEE + s);
        const double shank = distance(frame, KG_L_KNEE + s, KG_L_ANKLE + s);

        frame->torso_side[s] =
            ok[KG_L_SHOULDER + s] && ok[KG_L_HIP + s]
            && in_range(distance(frame, KG_L_SHOULDER + s, KG_L_HIP + s), MIN_TORSO_M, MAX_TORSO_M);
        frame->limb[KG_LIMB_LEG + s] =
            ok[KG_L_HIP + s] && ok[KG_L_KNEE + s] && ok[KG_L_ANKLE + s]
            && in_range(thigh, MIN_LEG_M, MAX_LEG_M) && in_range(shank, MIN_LEG_M, MAX_LEG_M)
            && in_range(thigh / shank, 0.5, 2.0);
        frame->limb[KG_LIMB_FOOT + s] =
            frame->limb[KG_LIMB_LEG + s] && ok[KG_L_HEEL + s] && ok[KG_L_FOOT_INDEX + s]
            && in_range(distance(frame, KG_L_HEEL + s, KG_L_FOOT_INDEX + s), 0.08, 0.40);
        frame->limb[KG_LIMB_ARM + s] =
            ok[KG_L_SHOULDER + s] && ok[KG_L_ELBOW + s] && ok[KG_L_WRIST + s]
            && in_range(distance(frame, KG_L_SHOULDER + s, KG_L_ELBOW + s), MIN_ARM_M, MAX_ARM_M)
            && in_range(distance(frame, KG_L_ELBOW + s, KG_L_WRIST + s), MIN_ARM_M, MAX_ARM_M);
        frame->knuckles[s] = middle(frame->point[L_INDEX + s], frame->point[L_PINKY + s]);
        frame->limb[KG_LIMB_HAND + s] =
            frame->limb[KG_LIMB_ARM + s] && ok[L_INDEX + s] && ok[L_PINKY + s]
            && in_range(kg_vec3_length(
                            kg_vec3_sub(frame->knuckles[s], frame->point[KG_L_WRIST + s])),
                        MIN_HAND_M, MAX_HAND_M);
    }
    frame->limb[KG_LIMB_TRUNK] = frame->torso_side[KG_LEFT] || frame->torso_side[KG_RIGHT];
    find_head(frame);
}

typedef struct {
    double x;
    double z;
    double length; /**< Sum of the lengths of all votes */
} direction_votes_t;

static void vote(direction_votes_t *votes, double x, double z)
{
    votes->x += x;
    votes->z += z;
    votes->length += sqrt(x * x + z * z);
}

/**
 * Where the person looks: hip line, shoulder line, feet and nose vote with their
 * length. Seen from the side the lines point into the depth, which is noisy,
 * but the feet and the nose are precise; from the front it is the other way
 * round. If the votes do not agree the direction stays unknown (NaN).
 */
static void find_direction(const kg_side_config_t *config, frame_t *frame)
{
    static const int line[2] = { KG_L_HIP, KG_L_SHOULDER };
    direction_votes_t votes = { 0.0, 0.0, 0.0 };
    double length;

    for (int i = 0; i < 2; i++) {
        if (frame->usable[line[i]] && frame->usable[line[i] + 1]) {
            kg_vec3_t left = kg_vec3_sub(frame->point[line[i]], frame->point[line[i] + 1]);

            vote(&votes, -left.z, left.x); /* left x up */
        }
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (frame->limb[KG_LIMB_FOOT + s]) {
            kg_vec3_t shank =
                kg_vec3_sub(frame->point[KG_L_ANKLE + s], frame->point[KG_L_KNEE + s]);
            kg_vec3_t foot =
                kg_vec3_sub(frame->point[KG_L_FOOT_INDEX + s], frame->point[KG_L_HEEL + s]);
            /* the foot of a leg that is lifted backwards points anywhere */
            double weight = kg_clamp(-shank.y / kg_vec3_length(shank), 0.0, 1.0);

            vote(&votes, foot.x * weight, foot.z * weight);
        }
    }
    if (frame->limb[KG_LIMB_HEAD]) {
        kg_vec3_t nose = kg_vec3_sub(frame->face, frame->ears);

        vote(&votes, nose.x, nose.z);
    }
    length = sqrt(votes.x * votes.x + votes.z * votes.z);
    frame->person.forward_x = NAN;
    frame->person.forward_z = NAN;
    if (votes.length >= 0.1 && length >= config->direction_min * votes.length) {
        frame->person.forward_x = votes.x / length;
        frame->person.forward_z = votes.z / length;
    }
}

/** Middle of the torso in the picture and the scale of the picture. */
static void find_place(const kg_side_input_t *input, frame_t *frame)
{
    static const int part[8] = { KG_L_SHOULDER, KG_R_SHOULDER, KG_L_HIP,   KG_R_HIP,
                                 KG_L_KNEE,     KG_R_KNEE,     KG_L_ANKLE, KG_R_ANKLE };
    const kg_landmark_t *image = input->image;
    double sum[4] = { 0.0 };
    double image_spread = 0.0;
    double world_spread = 0.0;
    int count = 0;

    frame->person.center_x = NAN;
    frame->person.center_y = NAN;
    frame->person.size = NAN;
    if (image == NULL) {
        return;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const int from = frame->torso_side[s] ? s : 1 - s;

        sum[0] += (image[KG_L_SHOULDER + from].x + image[KG_L_HIP + from].x) * input->aspect / 4.0;
        sum[1] += (image[KG_L_SHOULDER + from].y + image[KG_L_HIP + from].y) / 4.0;
    }
    if (frame->limb[KG_LIMB_TRUNK]) {
        frame->person.center_x = sum[0];
        frame->person.center_y = sum[1];
    }
    if (input->world == NULL) {
        frame->person.size = 1.0 / METRES_PER_FRAME_HEIGHT;
        return;
    }
    sum[0] = sum[1] = 0.0;
    for (int i = 0; i < 8; i++) {
        if (frame->usable[part[i]]) {
            sum[0] += image[part[i]].x * input->aspect;
            sum[1] += -image[part[i]].y;
            sum[2] += frame->point[part[i]].x;
            sum[3] += frame->point[part[i]].y;
            count++;
        }
    }
    for (int i = 0; i < 8; i++) {
        if (frame->usable[part[i]]) {
            image_spread += pow(image[part[i]].x * input->aspect - sum[0] / count, 2.0)
                            + pow(-image[part[i]].y - sum[1] / count, 2.0);
            world_spread += pow(frame->point[part[i]].x - sum[2] / count, 2.0)
                            + pow(frame->point[part[i]].y - sum[3] / count, 2.0);
        }
    }
    if (count >= 3 && world_spread > 0.02 && image_spread > 0.0) {
        frame->person.size = sqrt(image_spread / world_spread);
    }
}

/** True if @p next can be the same person as @p last, a frame later. */
static bool is_same_person(const kg_side_pose_t *pose, const kg_side_person_t *last,
                           const kg_side_person_t *next)
{
    const kg_side_config_t *config = &pose->config;
    const double dt = kg_clamp(pose->presence.clock - last->last, 0.0, 0.2);

    if (last->forward_x * next->forward_x + last->forward_z * next->forward_z
        < cos(config->turn_deg * KG_RAD_PER_DEG)) {
        return false; /* an unknown direction (NaN) passes */
    }
    if (last->size > next->size * config->jump_size
        || next->size > last->size * config->jump_size) {
        return false;
    }
    return !(hypot(next->center_x - last->center_x, next->center_y - last->center_y)
             > (config->jump_m + config->jump_m_per_s * dt) * last->size);
}

static void start_person(kg_side_person_t *person, const kg_side_person_t *seen, double clock)
{
    *person = *seen;
    person->known = true;
    person->since = clock;
    person->last = clock;
}

static void follow_person(const kg_side_pose_t *pose, kg_side_person_t *person,
                          const kg_side_person_t *seen)
{
    const double dt = pose->presence.clock - person->last;

    if (isfinite(seen->forward_x)) {
        const double weight = 1.0 - exp(-dt / pose->config.direction_tau_s);
        const double x = lerp(person->forward_x, seen->forward_x, weight);
        const double z = lerp(person->forward_z, seen->forward_z, weight);
        const double length = hypot(x, z);

        if (!isfinite(person->forward_x)) {
            person->forward_x = seen->forward_x;
            person->forward_z = seen->forward_z;
        } else if (length > 1e-6) {
            person->forward_x = x / length;
            person->forward_z = z / length;
        }
    }
    person->center_x = isfinite(seen->center_x) ? seen->center_x : person->center_x;
    person->center_y = isfinite(seen->center_y) ? seen->center_y : person->center_y;
    person->size = isfinite(seen->size) ? seen->size : person->size;
    person->last = pose->presence.clock;
}

/* ------------------------------------------------------ frame to angles */

/** A vector in the plane in which the person is looked at from the side. */
typedef struct {
    double forward;
    double up;
    double share; /**< Part of its length that lies in this plane */
} side_vector_t;

static side_vector_t side_vector(const kg_side_person_t *person, kg_vec3_t v)
{
    side_vector_t out;

    out.forward = v.x * person->forward_x + v.z * person->forward_z;
    out.up = v.y;
    out.share = hypot(out.forward, out.up) / kg_vec3_length(v);
    return out;
}

static side_vector_t side_between(const frame_t *frame, const kg_side_person_t *person, int from,
                                  int to)
{
    return side_vector(person, kg_vec3_sub(frame->point[to], frame->point[from]));
}

/** @p deg as the equal angle that is nearest to @p middle. */
static double wrap_deg(double deg, double middle)
{
    return deg - 360.0 * floor((deg - middle + 180.0) / 360.0);
}

/** Angle of a hanging limb from the vertical, + forwards. */
static double hanging_deg(side_vector_t v, double middle)
{
    return wrap_deg(atan2(v.forward, -v.up) * KG_DEG_PER_RAD, middle);
}

static double bend_deg(const frame_t *frame, int a, int b, int c)
{
    const kg_vec3_t none = { 0.0, 1.0, 0.0 };

    return kg_vec3_angle_deg(kg_vec3_unit(kg_vec3_sub(frame->point[b], frame->point[a]), none),
                             kg_vec3_unit(kg_vec3_sub(frame->point[c], frame->point[b]), none));
}

static bool measure_trunk(const kg_side_config_t *config, const frame_t *frame,
                          const kg_side_person_t *person, double *deg)
{
    kg_vec3_t spine = { 0.0, 0.0, 0.0 };
    side_vector_t v;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (frame->torso_side[s]) {
            spine = kg_vec3_add(spine, kg_vec3_sub(frame->point[KG_L_SHOULDER + s],
                                                   frame->point[KG_L_HIP + s]));
        }
    }
    v = side_vector(person, spine);
    *deg = wrap_deg(atan2(v.forward, v.up) * KG_DEG_PER_RAD, 35.0);
    return frame->limb[KG_LIMB_TRUNK] && v.share >= config->out_of_plane;
}

static bool measure_head(const kg_side_config_t *config, const frame_t *frame,
                         const kg_side_person_t *person, double trunk_deg, double *deg)
{
    const kg_vec3_t nose = kg_vec3_sub(frame->face, frame->ears);
    const side_vector_t v = side_vector(person, nose);
    const double ahead = frame->both_ears ? hypot(nose.x, nose.z) : v.forward;

    *deg = atan2(-v.up, ahead) * KG_DEG_PER_RAD - config->head_neutral_deg - trunk_deg;
    /* a head that is turned to the side says nothing about nodding */
    return frame->limb[KG_LIMB_HEAD] && v.forward >= 0.3 * kg_vec3_length(nose);
}

static bool measure_leg(const kg_side_config_t *config, const frame_t *frame,
                        const kg_side_person_t *person, int s, double *line_deg, double *knee_deg)
{
    const side_vector_t thigh = side_between(frame, person, KG_L_HIP + s, KG_L_KNEE + s);
    const side_vector_t shank = side_between(frame, person, KG_L_KNEE + s, KG_L_ANKLE + s);
    const double hip = hanging_deg(thigh, 50.0);
    const double in_plane = wrap_deg(hip - hanging_deg(shank, 0.0), 75.0);
    const double in_space = bend_deg(frame, KG_L_HIP + s, KG_L_KNEE + s, KG_L_ANKLE + s);
    /* The angle in space is right for knees that point outwards, but it cannot be
     * negative, so noise would always bend a straight knee. */
    const double weight = kg_clamp((in_space - 10.0) / 15.0, 0.0, 1.0);

    if (!frame->limb[KG_LIMB_LEG + s] || thigh.share < config->out_of_plane
        || shank.share < config->out_of_plane || in_plane < -WRONG_WAY_DEG) {
        return false;
    }
    *knee_deg =
        kg_clamp(lerp(in_plane, in_space, weight), config->lowest.knee[s], config->highest.knee[s]);
    *line_deg = hip - thigh_to_line_deg(*knee_deg);
    return true;
}

static bool measure_foot(const kg_side_config_t *config, const frame_t *frame,
                         const kg_side_person_t *person, int s, double *deg)
{
    const side_vector_t v = side_between(frame, person, KG_L_HEEL + s, KG_L_FOOT_INDEX + s);

    *deg = wrap_deg(atan2(v.up, v.forward) * KG_DEG_PER_RAD, -40.0);
    return frame->limb[KG_LIMB_FOOT + s] && v.share >= config->out_of_plane;
}

static bool measure_arm(const kg_side_config_t *config, const frame_t *frame,
                        const kg_side_person_t *person, int s, double *shoulder_deg,
                        double *elbow_deg)
{
    const side_vector_t upper = side_between(frame, person, KG_L_SHOULDER + s, KG_L_ELBOW + s);

    *shoulder_deg = kg_clamp(hanging_deg(upper, 60.0), config->lowest.shoulder[s],
                             config->highest.shoulder[s]);
    *elbow_deg = bend_deg(frame, KG_L_SHOULDER + s, KG_L_ELBOW + s, KG_L_WRIST + s);
    return frame->limb[KG_LIMB_ARM + s] && upper.share >= config->out_of_plane;
}

static bool measure_hand(const kg_side_config_t *config, const frame_t *frame,
                         const kg_side_person_t *person, int s, double *deg)
{
    const side_vector_t forearm = side_between(frame, person, KG_L_ELBOW + s, KG_L_WRIST + s);
    const side_vector_t hand =
        side_vector(person, kg_vec3_sub(frame->knuckles[s], frame->point[KG_L_WRIST + s]));

    *deg = kg_clamp(wrap_deg(hanging_deg(hand, 0.0) - hanging_deg(forearm, 0.0), 0.0),
                    config->lowest.wrist[s], config->highest.wrist[s]);
    return frame->limb[KG_LIMB_HAND + s] && forearm.share >= config->out_of_plane
           && hand.share >= config->out_of_plane;
}

/* --------------------------------------------------------- the live pose */

static double param_speed(const kg_side_config_t *config, int param)
{
    const kg_side_angles_t *speed = &config->speed;

    switch (param) {
    case KG_PARAM_TRUNK:
        return speed->trunk;
    case KG_PARAM_HEAD:
        return speed->head;
    case KG_PARAM_LINE:
    case KG_PARAM_LINE + 1:
        return speed->hip[param - KG_PARAM_LINE];
    case KG_PARAM_KNEE:
    case KG_PARAM_KNEE + 1:
        return speed->knee[param - KG_PARAM_KNEE];
    case KG_PARAM_FOOT:
    case KG_PARAM_FOOT + 1:
        return speed->ankle[param - KG_PARAM_FOOT];
    case KG_PARAM_SHOULDER:
    case KG_PARAM_SHOULDER + 1:
        return speed->shoulder[param - KG_PARAM_SHOULDER];
    case KG_PARAM_ELBOW:
    case KG_PARAM_ELBOW + 1:
        return speed->elbow[param - KG_PARAM_ELBOW];
    default:
        return speed->wrist[param - KG_PARAM_WRIST];
    }
}

static void reset_channel(kg_side_pose_t *pose, int param)
{
    kg_side_channel_t *channel = &pose->channel[param];

    kg_one_euro_init(&channel->filter, pose->config.smooth_side.min_cutoff_hz,
                     pose->config.smooth_side.beta, pose->config.d_cutoff_hz, KG_ONE_EURO_HOLD);
    channel->last = 0.0;
    channel->outlier_since = NAN;
}

/** Sets the smoothing for the direction the person looks. */
static void tune_channel(const kg_side_config_t *config, const kg_side_person_t *person, int param,
                         kg_one_euro_t *filter)
{
    const kg_side_smoothing_t *side = &config->smooth_side;
    const kg_side_smoothing_t *depth = &config->smooth_depth;
    /* 0 = seen from the side .. 1 = the angle comes mostly from the depth */
    const double share = fmin(1.0, 1.3 * fabs(person->forward_z));

    if (param >= KG_PARAM_WRIST) {
        side = &config->smooth_side_hand;
        depth = &config->smooth_depth_hand;
    } else if (param == KG_PARAM_HEAD || param >= KG_PARAM_FOOT) {
        side = &config->smooth_side_short;
        depth = &config->smooth_depth_short;
    }
    filter->min_cutoff_hz = lerp(side->min_cutoff_hz, depth->min_cutoff_hz, share);
    filter->beta = lerp(side->beta, depth->beta, share);
}

static void feed_channel(kg_side_pose_t *pose, const kg_side_person_t *person, int param,
                         double deg)
{
    const kg_side_config_t *config = &pose->config;
    const double clock = pose->presence.clock;
    kg_side_channel_t *channel = &pose->channel[param];
    const double dt = clock - channel->last;

    if (channel->filter.primed
        && fabs(deg - channel->filter.x) > config->outlier_deg + param_speed(config, param) * dt) {
        if (isnan(channel->outlier_since)) {
            channel->outlier_since = clock;
        }
        if (!elapsed(&pose->presence, channel->outlier_since, config->outlier_s)) {
            return;
        }
    }
    channel->outlier_since = NAN;
    tune_channel(config, person, param, &channel->filter);
    kg_one_euro_update_dt(&channel->filter, deg, dt);
    channel->last = clock;
}

/** First parameter of a limb; a leg and an arm have a second one two places further. */
static int limb_param(int limb)
{
    static const int first[KG_LIMB_COUNT] = {
        KG_PARAM_TRUNK,    KG_PARAM_HEAD,         KG_PARAM_LINE,  KG_PARAM_LINE + 1,
        KG_PARAM_FOOT,     KG_PARAM_FOOT + 1,     KG_PARAM_SHOULDER, KG_PARAM_SHOULDER + 1,
        KG_PARAM_WRIST,    KG_PARAM_WRIST + 1
    };

    return first[limb];
}

static int limb_param_count(int limb)
{
    const int left = limb % 2 == KG_LIMB_LEG % 2 ? limb : limb - 1;

    return left == KG_LIMB_LEG || left == KG_LIMB_ARM ? 2 : 1;
}

/** The same limb of the other side, -1 for the trunk and the head. */
static int other_limb(int limb)
{
    if (limb < KG_LIMB_LEG) {
        return -1;
    }
    return limb % 2 == KG_LIMB_LEG % 2 ? limb + 1 : limb - 1;
}

/** Notes that a limb was measured and feeds its filters. */
static void limb_measured(kg_side_pose_t *pose, const kg_side_person_t *person, int limb,
                          double first, double second)
{
    kg_side_limb_t *state = &pose->limb[limb];
    const double value[2] = { first, second };
    const bool new_run = !(pose->presence.clock - state->last_seen <= pose->presence.grace_s);

    if (new_run) {
        state->seen_since = pose->presence.clock;
    }
    state->last_seen = pose->presence.clock;
    for (int i = 0; i < limb_param_count(limb); i++) {
        const int param = limb_param(limb) + 2 * i;

        if (new_run) {
            reset_channel(pose, param);
        }
        feed_channel(pose, person, param, value[i]);
    }
}

/** Measures every limb of a frame; false if neither the trunk nor a leg could be used. */
static bool measure_frame(kg_side_pose_t *pose, const frame_t *frame,
                          const kg_side_person_t *person)
{
    const kg_side_config_t *config = &pose->config;
    double trunk = pose->live[KG_PARAM_TRUNK];
    double a;
    double b;
    bool any = false;

    if (measure_trunk(config, frame, person, &a)) {
        any = true;
        trunk = a;
        limb_measured(pose, person, KG_LIMB_TRUNK, a, 0.0);
    }
    if (measure_head(config, frame, person, trunk, &a)) {
        limb_measured(pose, person, KG_LIMB_HEAD, a, 0.0);
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (measure_leg(config, frame, person, s, &a, &b)) {
            any = true;
            limb_measured(pose, person, KG_LIMB_LEG + s, a, b);
        }
        if (measure_foot(config, frame, person, s, &a)) {
            limb_measured(pose, person, KG_LIMB_FOOT + s, a, 0.0);
        }
        if (measure_arm(config, frame, person, s, &a, &b)) {
            limb_measured(pose, person, KG_LIMB_ARM + s, a, b);
        }
        if (measure_hand(config, frame, person, s, &a)) {
            limb_measured(pose, person, KG_LIMB_HAND + s, a, 0.0);
        }
    }
    return any;
}

/** What a hidden limb shows after its hold time. */
static kg_limb_source_t substitute(const kg_side_pose_t *pose, int limb)
{
    const int other = other_limb(limb);

    if (other >= 0
        && (pose->limb[other].source == KG_LIMB_OWN || pose->limb[other].source == KG_LIMB_HELD)) {
        return KG_LIMB_OTHER;
    }
    return KG_LIMB_REST;
}

static void change_source(kg_side_pose_t *pose, int limb, kg_limb_source_t source)
{
    kg_side_limb_t *state = &pose->limb[limb];

    if (state->source == source) {
        return;
    }
    state->source = source;
    state->blend_start = pose->presence.clock;
    for (int i = 0; i < limb_param_count(limb); i++) {
        pose->limb_from[limb_param(limb) + 2 * i] = pose->live[limb_param(limb) + 2 * i];
    }
}

/** Decides after a good frame what every limb follows. */
static void step_limbs(kg_side_pose_t *pose)
{
    const kg_presence_t *presence = &pose->presence;

    for (int i = 0; i < KG_LIMB_COUNT; i++) {
        kg_side_limb_t *limb = &pose->limb[i];
        const bool recent = presence->clock - limb->last_seen <= presence->grace_s;

        if (limb->source == KG_LIMB_OWN) {
            if (!recent) {
                change_source(pose, i, KG_LIMB_HELD);
            }
        } else if (recent && elapsed(presence, limb->seen_since, presence->regain_s)) {
            change_source(pose, i, KG_LIMB_OWN);
        } else if (limb->source != KG_LIMB_HELD
                   || elapsed(presence, limb->last_seen, pose->config.limb_hold_s)) {
            change_source(pose, i, substitute(pose, i));
        }
    }
}

/** A person was found: every limb starts at once, the whole body is blended in. */
static void acquire_limbs(kg_side_pose_t *pose)
{
    for (int i = 0; i < KG_LIMB_COUNT; i++) {
        kg_side_limb_t *limb = &pose->limb[i];

        limb->source = pose->presence.clock - limb->last_seen <= pose->presence.grace_s
                           ? KG_LIMB_OWN
                           : KG_LIMB_REST;
        limb->blend_start = -INFINITY;
    }
    for (int i = 0; i < KG_LIMB_COUNT; i++) {
        if (pose->limb[i].source == KG_LIMB_REST) {
            pose->limb[i].source = substitute(pose, i);
        }
    }
}

static void update_live(kg_side_pose_t *pose, const double rest[KG_PARAM_COUNT])
{
    /* the limbs that copy another one come last */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < KG_LIMB_COUNT; i++) {
            const kg_side_limb_t *limb = &pose->limb[i];
            const double weight =
                ease(pose->presence.clock - limb->blend_start, pose->config.limb_blend_s);

            if ((limb->source == KG_LIMB_OTHER) != (pass == 1) || limb->source == KG_LIMB_HELD) {
                continue;
            }
            for (int k = 0; k < limb_param_count(i); k++) {
                const int param = limb_param(i) + 2 * k;
                double target = rest[param];

                if (limb->source == KG_LIMB_OWN) {
                    target = pose->channel[param].filter.x;
                } else if (limb->source == KG_LIMB_OTHER) {
                    target = pose->live[limb_param(other_limb(i)) + 2 * k];
                }
                pose->live[param] =
                    weight >= 1.0 ? target : lerp(pose->limb_from[param], target, weight);
            }
        }
    }
}

/* ------------------------------------------------------------ the update */

static void forget_person(kg_side_pose_t *pose)
{
    pose->person.known = false;
    pose->candidate.known = false;
}

static void forget_limbs(kg_side_pose_t *pose)
{
    for (int i = 0; i < KG_LIMB_COUNT; i++) {
        pose->limb[i].last_seen = NAN;
        pose->limb[i].seen_since = NAN;
    }
}

/** Somebody new in the frame: remembers them, or follows them if already known. */
static bool follow_candidate(kg_side_pose_t *pose, const kg_side_person_t *seen)
{
    kg_side_person_t *candidate = &pose->candidate;

    if (candidate->known && pose->presence.clock - candidate->last <= pose->presence.stale_s
        && is_same_person(pose, candidate, seen)) {
        follow_person(pose, candidate, seen);
        return true;
    }
    start_person(candidate, seen, pose->presence.clock);
    return false;
}

/**
 * Judges a frame with landmarks and feeds the filters if it can be trusted.
 * @param accepted True if a jump has lasted long enough to be believed.
 */
static kg_frame_quality_t take_person(kg_side_pose_t *pose, const kg_side_input_t *input,
                                      bool *accepted)
{
    frame_t frame;

    memset(&frame, 0, sizeof(frame));
    read_points(pose, input, &frame);
    check_limbs(&frame);
    if (!frame.limb[KG_LIMB_TRUNK] && !frame.limb[KG_LIMB_LEG] && !frame.limb[KG_LIMB_LEG + 1]) {
        return KG_FRAME_BAD;
    }
    find_direction(&pose->config, &frame);
    find_place(input, &frame);

    if (pose->presence.state == KG_BODY_TRACKING) {
        if (is_same_person(pose, &pose->person, &frame.person)) {
            pose->candidate.known = false;
            follow_person(pose, &pose->person, &frame.person);
        } else {
            follow_candidate(pose, &frame.person);
            if (!isfinite(pose->candidate.forward_x)
                || !elapsed(&pose->presence, pose->candidate.since, pose->config.jump_accept_s)) {
                return KG_FRAME_FROZEN;
            }
            pose->person = pose->candidate;
            pose->candidate.known = false;
            forget_limbs(pose);
            *accepted = true;
        }
        return measure_frame(pose, &frame, &pose->person) ? KG_FRAME_GOOD : KG_FRAME_BAD;
    }
    if (!follow_candidate(pose, &frame.person)) {
        forget_limbs(pose);
        pose->presence.good_since = NAN; /* the good frames must show the same person */
    }
    if (!isfinite(pose->candidate.forward_x)) {
        return KG_FRAME_BAD;
    }
    return measure_frame(pose, &frame, &pose->candidate) ? KG_FRAME_GOOD : KG_FRAME_BAD;
}

static kg_frame_quality_t take_camera(kg_side_pose_t *pose, const kg_side_input_t *input,
                                      bool *accepted)
{
    switch (input->camera) {
    case KG_CAMERA_OFF:
        forget_person(pose);
        return KG_FRAME_OFF;
    case KG_CAMERA_PERSON:
        if ((input->world == NULL && input->image == NULL)
            || (input->image != NULL && !(input->aspect > 0.0 && isfinite(input->aspect)))) {
            return KG_FRAME_BAD;
        }
        return take_person(pose, input, accepted);
    case KG_CAMERA_NO_PERSON:
        return KG_FRAME_BAD;
    case KG_CAMERA_NO_NEW_FRAME:
    default:
        return KG_FRAME_NONE;
    }
}

static void update_near_side(kg_side_pose_t *pose)
{
    /* z component of the person's left: forward = right in the picture shows the right side */
    const double left_z = -pose->person.forward_x;

    if (pose->presence.state == KG_BODY_TRACKING && fabs(left_z) >= pose->config.near_on) {
        pose->near_side = left_z > 0.0 ? KG_LEFT : KG_RIGHT;
    }
}

/** Limits one joint and its speed. */
static double limit_joint(double from, double to, double low, double high, double max_step)
{
    return from + kg_clamp(kg_clamp(to, low, high) - from, -max_step, max_step);
}

/** Moves the shown joints towards @p target; encoder knees go there at once. */
static void move_joints(kg_side_pose_t *pose, const kg_side_angles_t *target,
                        const bool from_encoder[2], double dt)
{
    const kg_side_angles_t *low = &pose->config.lowest;
    const kg_side_angles_t *high = &pose->config.highest;
    const kg_side_angles_t *speed = &pose->config.speed;
    const double step = pose->primed ? dt : 1e6; /* the first pose is shown at once */
    kg_side_angles_t *now = &pose->out.angles;

    now->trunk = limit_joint(now->trunk, target->trunk, low->trunk, high->trunk,
                             speed->trunk * step);
    now->head = limit_joint(now->head, target->head, low->head, high->head, speed->head * step);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        now->hip[s] = limit_joint(now->hip[s], target->hip[s], low->hip[s], high->hip[s],
                                  speed->hip[s] * step);
        now->knee[s] = from_encoder[s]
                           ? target->knee[s]
                           : limit_joint(now->knee[s], target->knee[s], low->knee[s],
                                         high->knee[s], speed->knee[s] * step);
        now->ankle[s] = limit_joint(now->ankle[s], target->ankle[s], low->ankle[s],
                                    high->ankle[s], speed->ankle[s] * step);
        now->shoulder[s] = limit_joint(now->shoulder[s], target->shoulder[s], low->shoulder[s],
                                       high->shoulder[s], speed->shoulder[s] * step);
        now->elbow[s] = limit_joint(now->elbow[s], target->elbow[s], low->elbow[s],
                                    high->elbow[s], speed->elbow[s] * step);
        now->wrist[s] = limit_joint(now->wrist[s], target->wrist[s], low->wrist[s],
                                    high->wrist[s], speed->wrist[s] * step);
    }
}

/** The camera's own knees, for the dashed leg. */
static void update_camera_knees(kg_side_pose_t *pose, double dt)
{
    const kg_side_config_t *config = &pose->config;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const kg_side_channel_t *channel = &pose->channel[KG_PARAM_KNEE + s];
        const double last = pose->out.camera_knee_deg[s];

        pose->out.seen[s] = pose->presence.state == KG_BODY_TRACKING
                            && pose->limb[KG_LIMB_LEG + s].source == KG_LIMB_OWN;
        if (!pose->out.seen[s]) {
            pose->out.camera_knee_deg[s] = NAN;
        } else {
            pose->out.camera_knee_deg[s] =
                limit_joint(isnan(last) ? channel->filter.x : last, channel->filter.x,
                            config->lowest.knee[s], config->highest.knee[s],
                            config->speed.knee[s] * dt);
        }
    }
}

kg_side_output_t kg_side_pose_update(kg_side_pose_t *pose, const kg_side_input_t *input)
{
    const double dt = kg_presence_advance(&pose->presence, input->t);
    double knee[2] = { NAN, NAN };
    double shown[KG_PARAM_COUNT];
    double rest[KG_PARAM_COUNT];
    double params[KG_PARAM_COUNT];
    bool from_encoder[2];
    bool accepted = false;
    bool restart;
    bool entered;
    int source = pose->sitting ? 4 : 0;
    double weight;
    kg_side_angles_t angles;
    kg_frame_quality_t quality;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        from_encoder[s] = input->knees_from_encoders && isfinite(input->knee_deg[s]);
        if (from_encoder[s]) {
            knee[s] = kg_clamp(input->knee_deg[s], pose->config.lowest.knee[s],
                               pose->config.highest.knee[s]);
            source |= 1 << s;
        }
    }
    angles = kg_side_pose_from_knees(knee, pose->sitting);
    to_params(&angles, rest);
    if (!pose->primed) {
        pose->out.angles = angles;
        pose->knee_source = source;
    }
    to_params(&pose->out.angles, shown);

    quality = take_camera(pose, input, &accepted);
    entered = kg_presence_update(&pose->presence, quality);
    if (entered && pose->presence.state == KG_BODY_TRACKING) {
        pose->person = pose->candidate;
        pose->candidate.known = false;
        acquire_limbs(pose);
    } else if (accepted) {
        acquire_limbs(pose);
    } else if (pose->presence.state == KG_BODY_TRACKING && quality == KG_FRAME_GOOD) {
        step_limbs(pose);
    }

    /* Whatever changes, the new pose is blended in from what is shown now. */
    restart = accepted || source != pose->knee_source;
    pose->knee_source = source;
    if (restart) {
        kg_presence_restart_blend(&pose->presence);
    }
    if (entered || restart) {
        memcpy(pose->from, shown, sizeof(shown));
    }
    if (pose->presence.state == KG_BODY_TRACKING) {
        update_live(pose, rest);
    }
    weight = kg_presence_blend(&pose->presence);
    for (int i = 0; i < KG_PARAM_COUNT; i++) {
        const double target = pose->presence.state == KG_BODY_TRACKING ? pose->live[i] : rest[i];

        params[i] = weight >= 1.0 ? target : lerp(pose->from[i], target, weight);
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (!from_encoder[s]) {
            knee[s] = params[KG_PARAM_KNEE + s];
        }
    }
    angles = to_angles(params, knee);
    move_joints(pose, &angles, from_encoder, dt);
    update_camera_knees(pose, dt);
    update_near_side(pose);
    pose->primed = true;
    pose->out.state = pose->presence.state;
    pose->out.near_side = pose->near_side;
    return pose->out;
}

/* ------------------------------------------------------------- the set-up */

static kg_side_angles_t same_on_both_sides(double trunk, double head, double hip, double knee,
                                           double ankle, double shoulder, double elbow,
                                           double wrist)
{
    kg_side_angles_t angles = { trunk,
                                head,
                                { hip, hip },
                                { knee, knee },
                                { ankle, ankle },
                                { shoulder, shoulder },
                                { elbow, elbow },
                                { wrist, wrist } };

    return angles;
}

void kg_side_pose_init(kg_side_pose_t *pose)
{
    kg_side_config_t *config = &pose->config;

    memset(pose, 0, sizeof(*pose));
    config->visibility_on = 0.5;
    config->visibility_off = 0.3;
    config->edge_margin = 0.03;
    config->limb_hold_s = 0.5;
    config->limb_blend_s = 0.4;
    config->jump_accept_s = 0.5;
    config->jump_m = 0.25;
    config->jump_m_per_s = 2.0;
    config->jump_size = 1.35;
    config->turn_deg = 100.0;
    config->direction_tau_s = 0.1;
    config->direction_min = 0.35;
    config->near_on = 0.25;
    config->out_of_plane = 0.35;
    config->outlier_deg = 30.0;
    config->outlier_s = 0.2;
    config->smooth_side = (kg_side_smoothing_t){ 2.0, 0.08 };
    config->smooth_side_short = (kg_side_smoothing_t){ 2.0, 0.06 };
    config->smooth_depth = (kg_side_smoothing_t){ 1.2, 0.018 };
    config->smooth_depth_short = (kg_side_smoothing_t){ 1.2, 0.008 };
    config->smooth_side_hand = (kg_side_smoothing_t){ 1.5, 0.04 };
    config->smooth_depth_hand = (kg_side_smoothing_t){ 1.0, 0.006 };
    config->d_cutoff_hz = 1.5;
    config->head_neutral_deg = 10.0;
    config->lowest = same_on_both_sides(-30.0, -50.0, -40.0, -5.0, -50.0, -60.0, 0.0, -60.0);
    config->highest = same_on_both_sides(100.0, 45.0, 140.0, 160.0, 40.0, 180.0, 150.0, 70.0);
    /* a squat to 120 degrees at 0.8 Hz needs 300 at the knee */
    config->speed = same_on_both_sides(200.0, 200.0, 330.0, 450.0, 250.0, 400.0, 350.0, 300.0);
    kg_presence_init(&pose->presence);
    kg_side_pose_reset(pose);
}

void kg_side_pose_reset(kg_side_pose_t *pose)
{
    const double none[2] = { NAN, NAN };

    kg_presence_reset(&pose->presence);
    pose->primed = false;
    pose->knee_source = 0;
    pose->near_side = KG_LEFT;
    memset(pose->gate, 0, sizeof(pose->gate));
    forget_person(pose);
    forget_limbs(pose);
    for (int i = 0; i < KG_PARAM_COUNT; i++) {
        reset_channel(pose, i);
        pose->live[i] = 0.0;
        pose->from[i] = 0.0;
        pose->limb_from[i] = 0.0;
    }
    for (int i = 0; i < KG_LIMB_COUNT; i++) {
        pose->limb[i].source = KG_LIMB_REST;
        pose->limb[i].blend_start = -INFINITY;
    }
    pose->out.angles = kg_side_pose_from_knees(none, pose->sitting);
    pose->out.state = KG_BODY_REST;
    pose->out.near_side = pose->near_side;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        pose->out.seen[s] = false;
        pose->out.camera_knee_deg[s] = NAN;
    }
}

void kg_side_pose_set_sitting(kg_side_pose_t *pose, bool sitting)
{
    pose->sitting = sitting; /* the next update blends to the new resting pose */
}

kg_side_input_t kg_side_input(double t)
{
    kg_side_input_t input = { 0 };

    input.t = t;
    input.camera = KG_CAMERA_OFF;
    input.aspect = 16.0 / 9.0;
    input.knee_deg[KG_LEFT] = NAN;
    input.knee_deg[KG_RIGHT] = NAN;
    return input;
}
