/**
 * @file retarget.c
 * @brief Camera landmarks to a pose of the stick figure (see kg/retarget.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/retarget.h"

#include <math.h>
#include <stddef.h>

#define MIN_VISIBILITY 0.4 /* a landmark below this is not trusted              */
#define FRAME_MARGIN 0.02  /* farther outside the frame than this is a guess    */
#define EASE_RATE 4.6      /* per second; exp(-4.6) = 1 %: 99 % back after 1 s  */
#define SYNTHETIC_SCALE 0.2 /* frame heights per body unit                      */

/* -------------------------------------------------------------- one frame */

/** One frame with its landmarks turned into the figure's axes. */
typedef struct {
    const kg_landmark_t *landmark;
    kg_vec3_t point[KG_LANDMARK_COUNT];
} frame_t;

static bool in_frame(const kg_landmark_t *landmark)
{
    return landmark->x >= -FRAME_MARGIN && landmark->x <= 1.0 + FRAME_MARGIN
           && landmark->y >= -FRAME_MARGIN && landmark->y <= 1.0 + FRAME_MARGIN;
}

static bool is_visible(const kg_landmark_t *landmark)
{
    return landmark->visibility >= MIN_VISIBILITY;
}

bool kg_leg_out_of_frame(const kg_landmark_t landmarks[KG_LANDMARK_COUNT], kg_side_t side)
{
    return !in_frame(&landmarks[KG_L_HIP + side]) || !in_frame(&landmarks[KG_L_KNEE + side])
           || !in_frame(&landmarks[KG_L_ANKLE + side]);
}

bool kg_leg_is_seen(const kg_landmark_t landmarks[KG_LANDMARK_COUNT], kg_side_t side)
{
    return !kg_leg_out_of_frame(landmarks, side) && is_visible(&landmarks[KG_L_HIP + side])
           && is_visible(&landmarks[KG_L_KNEE + side])
           && is_visible(&landmarks[KG_L_ANKLE + side]);
}

/** Direction between two landmarks, or @p fallback if one is not visible. */
static kg_vec3_t direction(const frame_t *frame, int from, int to, kg_vec3_t fallback)
{
    if (!is_visible(&frame->landmark[from]) || !is_visible(&frame->landmark[to])) {
        return fallback;
    }
    return kg_vec3_unit(kg_vec3_sub(frame->point[to], frame->point[from]), fallback);
}

/** A landmark that counts for the trunk: a guess outside the frame does not. */
static bool is_trusted(const frame_t *frame, int i)
{
    return is_visible(&frame->landmark[i]) && in_frame(&frame->landmark[i]);
}

/** Middle of the usable ones of a left and a right landmark; false if there is none. */
static bool centre(const frame_t *frame, int left, bool use_left, bool use_right, kg_vec3_t *out)
{
    kg_vec3_t a = frame->point[use_left ? left : left + 1];
    kg_vec3_t b = frame->point[use_right ? left + 1 : left];

    *out = kg_vec3_scale(kg_vec3_add(a, b), 0.5);
    return use_left || use_right;
}

/** Spine direction and the line from the right to the left side. */
static void set_trunk(kg_pose_t *pose, const frame_t *frame, const kg_pose_t *base)
{
    static const int left[2] = { KG_L_SHOULDER, KG_L_HIP };
    kg_vec3_t middle[2];
    kg_vec3_t across = { 0.0, 0.0, 0.0 };
    bool complete = true;

    for (int i = 0; i < 2; i++) {
        bool use_left = is_trusted(frame, left[i]);
        bool use_right = is_trusted(frame, left[i] + 1);

        complete = centre(frame, left[i], use_left, use_right, &middle[i]) && complete;
        if (use_left && use_right) {
            across = kg_vec3_add(
                across, kg_vec3_sub(frame->point[left[i]], frame->point[left[i] + 1]));
        }
    }
    pose->up = complete ? kg_vec3_unit(kg_vec3_sub(middle[0], middle[1]), base->up) : base->up;
    /* square to the spine */
    across = kg_vec3_sub(across, kg_vec3_scale(pose->up, kg_vec3_dot(across, pose->up)));
    pose->lateral = kg_vec3_unit(across, base->lateral);
}

static void set_nose(kg_pose_t *pose, const frame_t *frame, const kg_pose_t *base)
{
    kg_vec3_t ears;

    pose->nose = base->nose;
    if (centre(frame, KG_L_EAR, is_visible(&frame->landmark[KG_L_EAR]),
               is_visible(&frame->landmark[KG_R_EAR]), &ears)
        && is_visible(&frame->landmark[KG_NOSE])) {
        pose->nose = kg_vec3_unit(kg_vec3_sub(frame->point[KG_NOSE], ears), base->nose);
    }
}

kg_pose_t kg_pose_from_landmarks(const kg_landmark_t landmarks[KG_LANDMARK_COUNT], double aspect,
                                 const kg_pose_t *previous, double depth_gain)
{
    const kg_pose_t base = previous != NULL ? *previous : kg_standing_pose();
    kg_pose_t pose = base;
    frame_t frame;

    frame.landmark = landmarks;
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        frame.point[i] = kg_vec3(landmarks[i].x * aspect, landmarks[i].y,
                                 -landmarks[i].z * aspect * depth_gain);
    }
    set_trunk(&pose, &frame, &base);
    set_nose(&pose, &frame, &base);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        pose.upper_arm[s] =
            direction(&frame, KG_L_SHOULDER + s, KG_L_ELBOW + s, base.upper_arm[s]);
        pose.forearm[s] = direction(&frame, KG_L_ELBOW + s, KG_L_WRIST + s, base.forearm[s]);
        if (kg_leg_is_seen(landmarks, (kg_side_t)s)) {
            pose.thigh[s] = direction(&frame, KG_L_HIP + s, KG_L_KNEE + s, base.thigh[s]);
            pose.shank[s] = direction(&frame, KG_L_KNEE + s, KG_L_ANKLE + s, base.shank[s]);
            pose.foot[s] = direction(&frame, KG_L_ANKLE + s, KG_L_FOOT_INDEX + s, base.foot[s]);
        }
    }
    return pose;
}

/* -------------------------------------------------------------- smoothing */

static kg_vec3_t blend(kg_vec3_t a, kg_vec3_t b, double weight)
{
    return kg_vec3_unit(kg_vec3_add(kg_vec3_scale(a, 1.0 - weight), kg_vec3_scale(b, weight)), b);
}

kg_pose_t kg_blend_poses(const kg_pose_t *a, const kg_pose_t *b, double weight)
{
    kg_pose_t out;

    out.up = blend(a->up, b->up, weight);
    out.lateral = blend(a->lateral, b->lateral, weight);
    out.nose = blend(a->nose, b->nose, weight);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        out.thigh[s] = blend(a->thigh[s], b->thigh[s], weight);
        out.shank[s] = blend(a->shank[s], b->shank[s], weight);
        out.foot[s] = blend(a->foot[s], b->foot[s], weight);
        out.upper_arm[s] = blend(a->upper_arm[s], b->upper_arm[s], weight);
        out.forearm[s] = blend(a->forearm[s], b->forearm[s], weight);
    }
    return out;
}

void kg_pose_tracker_init(kg_pose_tracker_t *tracker, double smoothing, double depth_gain)
{
    tracker->smoothing = smoothing;
    tracker->depth_gain = depth_gain;
    kg_pose_tracker_reset(tracker);
}

void kg_pose_tracker_reset(kg_pose_tracker_t *tracker)
{
    tracker->primed = false;
    tracker->pose = kg_standing_pose();
    tracker->last_time = 0.0;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        tracker->lost[s] = false;
        tracker->lost_since[s] = 0.0;
    }
}

/** Lets a leg that has been out of the frame for a while stand up again. */
static void ease_lost_leg(kg_pose_tracker_t *tracker, int s, double now, double dt)
{
    const kg_pose_t standing = kg_standing_pose();
    double weight = 1.0 - exp(-EASE_RATE * dt);

    if (!tracker->lost[s]) {
        tracker->lost[s] = true;
        tracker->lost_since[s] = now;
    }
    if (now - tracker->lost_since[s] < KG_LEG_HOLD_S) {
        return;
    }
    tracker->pose.thigh[s] = blend(tracker->pose.thigh[s], standing.thigh[s], weight);
    tracker->pose.shank[s] = blend(tracker->pose.shank[s], standing.shank[s], weight);
    tracker->pose.foot[s] = blend(tracker->pose.foot[s], standing.foot[s], weight);
}

void kg_pose_tracker_update(kg_pose_tracker_t *tracker,
                            const kg_landmark_t landmarks[KG_LANDMARK_COUNT], double aspect,
                            double now)
{
    const kg_pose_t newest = kg_pose_from_landmarks(
        landmarks, aspect, tracker->primed ? &tracker->pose : NULL, tracker->depth_gain);
    double dt = tracker->primed ? fmax(0.0, now - tracker->last_time) : 0.0;

    tracker->pose =
        tracker->primed ? kg_blend_poses(&tracker->pose, &newest, tracker->smoothing) : newest;
    tracker->primed = true;
    tracker->last_time = now;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (kg_leg_out_of_frame(landmarks, (kg_side_t)s)) {
            ease_lost_leg(tracker, s, now, dt);
        } else {
            tracker->lost[s] = false; /* seen, or only hidden */
        }
    }
}

/* ---------------------------------------- landmarks without a camera */

void kg_synthetic_landmarks(const kg_pose_t *pose, double aspect, double facing,
                            kg_landmark_t out[KG_LANDMARK_COUNT])
{
    const kg_joints_t joints = kg_pose_joints(pose);
    const kg_vec3_t to_ear = kg_vec3_scale(pose->lateral, KG_FIGURE_HEAD_RADIUS);
    const double middle_y = joints.top.y / 2.0;
    kg_vec3_t point[KG_LANDMARK_COUNT];
    bool known[KG_LANDMARK_COUNT] = { false };

    point[KG_NOSE] = joints.nose;
    known[KG_NOSE] = true;
    point[KG_L_EAR] = kg_vec3_add(joints.head, to_ear);
    point[KG_R_EAR] = kg_vec3_sub(joints.head, to_ear);
    known[KG_L_EAR] = known[KG_R_EAR] = true;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const int index[] = { KG_L_SHOULDER, KG_L_ELBOW, KG_L_WRIST,     KG_L_HIP,
                              KG_L_KNEE,     KG_L_ANKLE, KG_L_FOOT_INDEX };
        const kg_vec3_t joint[] = { joints.shoulder[s], joints.elbow[s], joints.hand[s],
                                    joints.hip[s],      joints.knee[s],  joints.ankle[s],
                                    joints.toe[s] };

        for (int i = 0; i < 7; i++) {
            point[index[i] + s] = joint[i];
            known[index[i] + s] = true;
        }
    }
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = (kg_landmark_t){ 0.5, 0.5, 0.0, 0.0 };
        if (known[i]) {
            out[i].x += facing * point[i].x * SYNTHETIC_SCALE / aspect;
            out[i].y += (point[i].y - middle_y) * SYNTHETIC_SCALE;
            out[i].z = -point[i].z * SYNTHETIC_SCALE / aspect;
            out[i].visibility = 0.95;
        }
    }
}
