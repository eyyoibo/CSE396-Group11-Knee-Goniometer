/**
 * @file figure2d.c
 * @brief Geometry of the 2D figure (see kg/figure2d.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/figure2d.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "kg/vec3.h"

/* ----------------------------------------------------------- small pieces */

kg_vec2_t kg_vec2(double x, double y)
{
    kg_vec2_t v = { x, y };

    return v;
}

static kg_vec2_t add(kg_vec2_t a, kg_vec2_t b)
{
    return kg_vec2(a.x + b.x, a.y + b.y);
}

static kg_vec2_t sub(kg_vec2_t a, kg_vec2_t b)
{
    return kg_vec2(a.x - b.x, a.y - b.y);
}

static kg_vec2_t scale(kg_vec2_t a, double k)
{
    return kg_vec2(a.x * k, a.y * k);
}

static kg_vec2_t mix(kg_vec2_t a, kg_vec2_t b, double weight)
{
    return add(a, scale(sub(b, a), weight));
}

static double length(kg_vec2_t v)
{
    return hypot(v.x, v.y);
}

static double dot(kg_vec2_t a, kg_vec2_t b)
{
    return a.x * b.x + a.y * b.y;
}

static double cross(kg_vec2_t a, kg_vec2_t b)
{
    return a.x * b.y - a.y * b.x;
}

/** Direction from @p a to @p b with length 1; zero if they are the same point. */
static kg_vec2_t direction(kg_vec2_t a, kg_vec2_t b)
{
    const kg_vec2_t v = sub(b, a);
    const double n = length(v);

    return n > 0.0 ? scale(v, 1.0 / n) : v;
}

kg_vec2_t kg_vec2_rotate(kg_vec2_t v, double rad)
{
    const double c = cos(rad);
    const double s = sin(rad);

    return kg_vec2(v.x * c - v.y * s, v.x * s + v.y * c);
}

void kg_image_points(const kg_landmark_t image[KG_LANDMARK_COUNT], double frame_width,
                     double frame_height, kg_vec2_t out[KG_LANDMARK_COUNT])
{
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = kg_vec2(image[i].x * frame_width, image[i].y * frame_height);
    }
}

/** Shoulder to hip to knee to ankle of the better-seen side. */
static double body_length(const kg_landmark_t *image, const kg_vec2_t *points)
{
    const int s =
        image[KG_L_KNEE].visibility >= image[KG_R_KNEE].visibility ? KG_LEFT : KG_RIGHT;

    return length(sub(points[KG_L_SHOULDER + s], points[KG_L_HIP + s]))
           + length(sub(points[KG_L_HIP + s], points[KG_L_KNEE + s]))
           + length(sub(points[KG_L_KNEE + s], points[KG_L_ANKLE + s]));
}

kg_fit_t kg_fit_body(const kg_landmark_t image[KG_LANDMARK_COUNT], double frame_width,
                     double frame_height, double view_width, double view_height, double fill)
{
    const int s =
        image[KG_L_KNEE].visibility >= image[KG_R_KNEE].visibility ? KG_LEFT : KG_RIGHT;
    kg_vec2_t points[KG_LANDMARK_COUNT];
    kg_fit_t fit;
    double body;
    double lowest = -INFINITY;

    kg_image_points(image, frame_width, frame_height, points);
    body = body_length(image, points);
    fit.scale = body > 1.0 ? view_height * fill / body : 1.0;
    for (int i = KG_L_ANKLE; i <= KG_R_FOOT_INDEX; i++) {
        if (image[i].visibility >= 0.3) {
            lowest = fmax(lowest, points[i].y);
        }
    }
    if (!isfinite(lowest)) {
        lowest = points[KG_L_ANKLE + s].y;
    }
    fit.offset_x =
        view_width / 2.0 - (points[KG_L_HIP].x + points[KG_R_HIP].x) / 2.0 * fit.scale;
    fit.offset_y = view_height * KG_FIGURE2D_GROUND - lowest * fit.scale;
    return fit;
}

kg_fit_t kg_blend_fit(const kg_fit_t *previous, kg_fit_t next, double factor)
{
    kg_fit_t fit;

    if (previous == NULL || !isfinite(previous->scale)) {
        return next;
    }
    fit.scale = previous->scale + (next.scale - previous->scale) * factor;
    fit.offset_x = previous->offset_x + (next.offset_x - previous->offset_x) * factor;
    fit.offset_y = previous->offset_y + (next.offset_y - previous->offset_y) * factor;
    return fit;
}

kg_vec2_t kg_apply_fit(kg_vec2_t point, kg_fit_t fit)
{
    return kg_vec2(point.x * fit.scale + fit.offset_x, point.y * fit.scale + fit.offset_y);
}

int kg_bend_sign(kg_vec2_t hip, kg_vec2_t knee, kg_vec2_t ankle, kg_vec2_t heel, kg_vec2_t toe)
{
    const kg_vec2_t thigh = sub(knee, hip);
    const kg_vec2_t shank = sub(ankle, knee);
    const kg_vec2_t forward = sub(toe, heel);
    const double lengths = length(thigh) * length(shank);
    const double sine = lengths > 0.0 ? cross(thigh, shank) / lengths : 0.0;

    if (fabs(sine) > sin(10.0 * KG_RAD_PER_DEG)) {
        return sine > 0.0 ? 1 : -1;
    }
    /* Toes point forward; a bending shank moves backwards, away from them. */
    return dot(kg_vec2_rotate(thigh, 0.3), forward) < dot(kg_vec2_rotate(thigh, -0.3), forward)
               ? 1
               : -1;
}

kg_vec2_t kg_shank_at(kg_vec2_t hip, kg_vec2_t knee, double flexion_deg, double shank_length,
                      int sign)
{
    const kg_vec2_t shank =
        kg_vec2_rotate(direction(hip, knee), sign * fmax(0.0, flexion_deg) * KG_RAD_PER_DEG);

    return add(knee, scale(shank, shank_length));
}

double kg_flexion_towards(kg_vec2_t hip, kg_vec2_t knee, kg_vec2_t point)
{
    const kg_vec2_t thigh = sub(knee, hip);
    const kg_vec2_t shank = sub(point, knee);
    double cosine;

    if (length(thigh) < 1e-6 || length(shank) < 1e-6) {
        return 0.0;
    }
    cosine = dot(thigh, shank) / (length(thigh) * length(shank));
    return kg_clamp(acos(kg_clamp(cosine, -1.0, 1.0)) * KG_DEG_PER_RAD, 0.0,
                    KG_FIGURE2D_MAX_KNEE_DEG);
}

double kg_flexion_dragged(kg_vec2_t hip, kg_vec2_t knee, kg_vec2_t point, int sign)
{
    const kg_vec2_t thigh = sub(knee, hip);
    const kg_vec2_t shank = sub(point, knee);
    const double deg = sign * atan2(cross(thigh, shank), dot(thigh, shank)) * KG_DEG_PER_RAD;

    if (deg < -110.0) { /* above the knee: nearer to fully bent than to straight */
        return KG_FIGURE2D_MAX_DRAG_DEG;
    }
    return kg_clamp(deg, 0.0, KG_FIGURE2D_MAX_DRAG_DEG);
}

kg_protractor_t kg_protractor(kg_vec2_t hip, kg_vec2_t knee, double flexion_deg, double radius,
                              int sign)
{
    const kg_vec2_t zero = direction(hip, knee);
    const double sweep = kg_clamp(flexion_deg, 0.0, 180.0);
    kg_protractor_t arc;

    memset(&arc, 0, sizeof(arc));
    arc.radius = radius;
    arc.start_deg = atan2(zero.y, zero.x) * KG_DEG_PER_RAD;
    arc.sweep_deg = sweep * KG_RAD_PER_DEG < 1e-3 ? 0.0 : sign * sweep;
    arc.start = add(knee, scale(zero, radius));
    arc.end = add(knee, scale(kg_vec2_rotate(zero, sign * sweep * KG_RAD_PER_DEG), radius));
    arc.label_at = add(
        knee, scale(kg_vec2_rotate(zero, sign * sweep / 2.0 * KG_RAD_PER_DEG), radius + 16.0));
    for (int deg = 0; deg <= 180 && deg <= flexion_deg + 1e-6; deg += 10) {
        const kg_vec2_t d = kg_vec2_rotate(zero, sign * deg * KG_RAD_PER_DEG);

        arc.tick[arc.tick_count][0] = add(knee, scale(d, radius - (deg % 30 == 0 ? 7.0 : 4.0)));
        arc.tick[arc.tick_count][1] = add(knee, scale(d, radius));
        arc.tick_count++;
    }
    return arc;
}

kg_vec2_t kg_knee_tag_at(kg_vec2_t hip, kg_vec2_t knee, int sign, double distance, kg_size2_t tag,
                         kg_box_t box)
{
    const kg_vec2_t thigh =
        length(sub(knee, hip)) > 1e-6 ? direction(hip, knee) : kg_vec2(0.0, 1.0);
    const kg_vec2_t d = kg_vec2_rotate(thigh, (sign >= 0 ? -90.0 : 90.0) * KG_RAD_PER_DEG);

    return kg_vec2(kg_clamp(knee.x + d.x * (distance + tag.width / 2.0), tag.width / 2.0 + 2.0,
                            box.width - tag.width / 2.0 - 2.0),
                   kg_clamp(knee.y + d.y * (distance + tag.height / 2.0),
                            box.top + tag.height / 2.0, box.bottom - tag.height / 2.0));
}

void kg_separate_tags(kg_vec2_t *a, kg_vec2_t *b, kg_size2_t tag, kg_box_t box)
{
    const double gap = tag.height + 4.0;
    kg_vec2_t middle;

    if (fabs(a->x - b->x) >= tag.width + 2.0 || fabs(a->y - b->y) >= tag.height + 2.0) {
        return;
    }
    middle.x = (a->x + b->x) / 2.0;
    middle.y = kg_clamp((a->y + b->y) / 2.0, box.top + tag.height / 2.0 + gap / 2.0,
                        box.bottom - tag.height / 2.0 - gap / 2.0);
    *a = kg_vec2(middle.x, middle.y - gap / 2.0);
    *b = kg_vec2(middle.x, middle.y + gap / 2.0);
}

/* ------------------------------------------------------ synthetic person */

/* Lengths of the person, metres. */
#define THIGH 0.45
#define SHANK 0.43
#define FOOT 0.2
#define TRUNK 0.52
#define NECK 0.12
#define UPPER_ARM 0.3
#define FOREARM 0.27
#define HAND 0.08
#define SOLE 0.08 /* ankle above the floor */
#define HIP_HALF_WIDTH 0.1
#define SHOULDER_HALF_WIDTH 0.18

#define SCENE_HEIGHT 1.9 /* metres of the scene on 80 % of the picture's height */
#define FLOOR_Y 0.94     /* the floor in the picture */
#define LEAST_WIDTH 0.05 /* of hips and shoulders together, metres */

kg_person_options_t kg_person_options(void)
{
    kg_person_options_t options = { 0.0, 0.0, false, KG_LEFT, 0.8 };

    return options;
}

/** A vector of @p size at @p rad from straight down, + forwards; y up. */
static kg_vec2_t hanging(double rad, double size)
{
    return kg_vec2(sin(rad) * size, -cos(rad) * size);
}

/** The person from the side, in metres: x forwards, y up, floor at 0. */
typedef struct {
    double thigh;
    double shank;
    double knee[2]; /* rad */
    bool sitting;
    kg_vec2_t point[KG_LANDMARK_COUNT];
} skeleton_t;

static double leg_height(const skeleton_t *body, double knee)
{
    return body->thigh * cos(0.6 * knee) + body->shank * cos(0.4 * knee) + SOLE;
}

static void place_leg(skeleton_t *body, int s, kg_vec2_t hip)
{
    const double knee = body->knee[s];
    /* Squat: the shank leans forwards by 0.4 of the knee angle. */
    const double thigh_angle = body->sitting ? 90.0 * KG_RAD_PER_DEG : 0.6 * knee;
    const double shank_angle = thigh_angle - knee;
    const double foot_angle = body->sitting ? shank_angle : 0.0; /* the foot hangs on the shank */
    kg_vec2_t *p = body->point;

    p[KG_L_HIP + s] = hip;
    p[KG_L_KNEE + s] = add(hip, hanging(thigh_angle, body->thigh));
    p[KG_L_ANKLE + s] = add(p[KG_L_KNEE + s], hanging(shank_angle, body->shank));
    p[KG_L_HEEL + s] =
        add(p[KG_L_ANKLE + s], kg_vec2_rotate(kg_vec2(-0.06, -0.06), foot_angle));
    p[KG_L_FOOT_INDEX + s] =
        add(p[KG_L_ANKLE + s], kg_vec2_rotate(kg_vec2(FOOT, -0.07), foot_angle));
}

static void place_arm(skeleton_t *body, int s, kg_vec2_t neck, double bend)
{
    /* squat: the arms reach forwards for balance; sitting: hands on the thighs */
    const double reach = body->sitting ? 15.0 * KG_RAD_PER_DEG : fmin(1.6, 0.9 * bend);
    const double forearm =
        body->sitting ? 60.0 * KG_RAD_PER_DEG : reach + 0.25 * (1.0 - bend / 2.6);
    const double hand = body->sitting ? 80.0 * KG_RAD_PER_DEG : reach + 0.2;
    kg_vec2_t *p = body->point;

    p[KG_L_SHOULDER + s] = add(neck, kg_vec2(0.0, -0.02));
    p[KG_L_ELBOW + s] = add(p[KG_L_SHOULDER + s], hanging(reach, UPPER_ARM));
    p[KG_L_WRIST + s] = add(p[KG_L_ELBOW + s], hanging(forearm, FOREARM));
    p[19 + s] = add(p[KG_L_WRIST + s], hanging(hand, HAND));  /* index finger */
    p[17 + s] = add(p[19 + s], kg_vec2(-0.02, 0.005));        /* little finger */
    p[21 + s] = add(p[KG_L_WRIST + s], kg_vec2(0.04, 0.02)); /* thumb */
}

static void place_person(skeleton_t *body)
{
    /* inner eye, eye, outer eye, ear */
    static const kg_vec2_t face[4] = { { 0.085, 0.03 }, { 0.08, 0.03 }, { 0.07, 0.03 },
                                       { 0.0, 0.01 } };
    const double bend = (body->knee[KG_LEFT] + body->knee[KG_RIGHT]) / 2.0;
    const double lean = body->sitting ? 0.0 : 0.45 * bend;
    kg_vec2_t pelvis;
    kg_vec2_t neck;
    kg_vec2_t head;

    if (body->sitting) {
        pelvis = kg_vec2(-body->thigh / 2.0, body->shank + SOLE);
    } else {
        /* The feet stay in place: the hips move back as the knees bend. */
        pelvis.x = body->shank * sin(0.4 * bend) - body->thigh * sin(0.6 * bend);
        pelvis.y =
            (leg_height(body, body->knee[KG_LEFT]) + leg_height(body, body->knee[KG_RIGHT])) / 2.0;
    }
    neck = add(pelvis, kg_vec2(sin(lean) * TRUNK, cos(lean) * TRUNK));
    head = add(neck, kg_vec2(sin(lean * 0.6) * (NECK + 0.1), cos(lean * 0.6) * (NECK + 0.1)));
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        place_leg(body, s, pelvis);
        place_arm(body, s, neck, bend);
        for (int i = 0; i < 3; i++) {
            body->point[(s == KG_LEFT ? 1 : 4) + i] = add(head, face[i]);
        }
        body->point[KG_L_EAR + s] = add(head, face[3]);
        body->point[9 + s] = add(head, kg_vec2(0.085, -0.05)); /* mouth */
    }
    body->point[KG_NOSE] = add(head, kg_vec2(0.1, -0.01));
}

/** The person's own side of a landmark; the nose belongs to neither. */
static kg_side_t side_of(int i)
{
    if (i == KG_NOSE) {
        return KG_SIDE_NONE;
    }
    if (i <= 6) {
        return i <= 3 ? KG_LEFT : KG_RIGHT;
    }
    return i % 2 == 1 ? KG_LEFT : KG_RIGHT;
}

/** Distance of a landmark from the middle of the body, metres. */
static double half_width(int i)
{
    static const double face[7] = { 0.0, 0.015, 0.03, 0.045, 0.015, 0.03, 0.045 };

    if (i <= 6) {
        return face[i];
    }
    if (i == KG_L_EAR || i == KG_R_EAR) {
        return 0.075;
    }
    if (i < KG_L_SHOULDER) {
        return 0.02;
    }
    if (i < KG_L_ELBOW) {
        return SHOULDER_HALF_WIDTH;
    }
    if (i < KG_L_HIP) {
        return SHOULDER_HALF_WIDTH + (i == 17 || i == 18 ? 0.035 : 0.02);
    }
    return HIP_HALF_WIDTH;
}

static double visibility_of(int i, bool far, double far_visibility)
{
    if (!far) {
        if (i >= KG_L_ELBOW && i <= 22) {
            return i <= KG_R_ELBOW ? 0.97 : i <= KG_R_WRIST ? 0.96 : 0.9;
        }
        return 0.98;
    }
    if (i < KG_L_SHOULDER) {
        return i == KG_L_EAR || i == KG_R_EAR ? 0.7 : 0.9;
    }
    if (i <= KG_R_SHOULDER) {
        return fmax(0.6, far_visibility);
    }
    if (i <= KG_R_WRIST) {
        return fmax(0.5, far_visibility - 0.1);
    }
    return i <= 22 ? 0.5 : far_visibility;
}

static double knee_rad(double deg)
{
    return isfinite(deg) ? kg_clamp(deg, 0.0, KG_FIGURE2D_MAX_KNEE_DEG) * KG_RAD_PER_DEG : 0.0;
}

void kg_synthetic_person(double left_knee_deg, double right_knee_deg,
                         const kg_person_options_t *options, double aspect,
                         kg_landmark_t image[KG_LANDMARK_COUNT],
                         kg_landmark_t world[KG_LANDMARK_COUNT])
{
    const double forward = options->near_side == KG_RIGHT ? 1.0 : -1.0; /* on the screen */
    const double per_metre = 0.8 / SCENE_HEIGHT;
    skeleton_t body;
    kg_vec2_t hip;
    double middle_x;

    body.thigh = options->thigh_m > 0.0 ? options->thigh_m : THIGH;
    body.shank = options->shank_m > 0.0 ? options->shank_m : SHANK;
    body.knee[KG_LEFT] = knee_rad(left_knee_deg);
    body.knee[KG_RIGHT] = knee_rad(right_knee_deg);
    body.sitting = options->sitting;
    place_person(&body);
    hip = body.point[KG_L_HIP];
    middle_x = body.sitting ? 0.0 : (hip.x + body.point[KG_L_ANKLE].x) / 2.0;
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        const kg_side_t side = side_of(i);
        const bool far = side != KG_SIDE_NONE && side != options->near_side;
        const double z = far ? half_width(i) : -half_width(i);
        const double visibility = visibility_of(i, far, options->far_visibility);

        if (image != NULL) {
            image[i].x = 0.5 + forward * (body.point[i].x - middle_x) * per_metre / aspect;
            image[i].y = FLOOR_Y - body.point[i].y * per_metre;
            image[i].z = z;
            image[i].visibility = visibility;
        }
        if (world != NULL) {
            world[i].x = forward * (body.point[i].x - hip.x);
            world[i].y = hip.y - body.point[i].y;
            world[i].z = z;
            world[i].visibility = visibility;
        }
    }
}

bool kg_front_points(const kg_landmark_t world[KG_LANDMARK_COUNT],
                     kg_vec2_t out[KG_LANDMARK_COUNT])
{
    /* from the right side of the body to the left one, seen from above */
    const double x = world[KG_L_HIP].x - world[KG_R_HIP].x + world[KG_L_SHOULDER].x
                     - world[KG_R_SHOULDER].x;
    const double z = world[KG_L_HIP].z - world[KG_R_HIP].z + world[KG_L_SHOULDER].z
                     - world[KG_R_SHOULDER].z;
    const double width = hypot(x, z);

    if (!isfinite(width) || width < LEAST_WIDTH) {
        return false;
    }
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = kg_vec2((world[i].x * x + world[i].z * z) / width, world[i].y);
    }
    return true;
}

/* ------------------------------------------------------- the moving figure */

#define VISIBILITY_ON 0.5
#define VISIBILITY_OFF 0.3
#define EDGE_MARGIN 0.03
#define FIT_TAU_S 0.174      /* a quarter of the way in 50 ms, as on the phone      */
#define SMOOTH_CUTOFF_HZ 2.0 /* One Euro filter of the points, in body lengths      */
#define SMOOTH_BETA 10.0
#define FINGER_BETA 50.0     /* they move little against the wrist                  */
#define SMOOTH_D_CUTOFF_HZ 1.5
#define FIRST_FINGER 17      /* little finger, index, thumb: left and right in turn */
#define LAST_FINGER 22
#define FADE_TAU_S 0.08      /* a landmark that comes or goes                       */
#define FALLBACK_TAU_S 0.12
#define LEG_HOLD_S 0.5       /* a hidden leg keeps its shape, then copies the other */
#define LEG_BLEND_S 0.4
#define JUMP_ACCEPT_S 0.5
#define JUMP_LENGTHS 0.18    /* of the body length: another person ...              */
#define JUMP_LENGTHS_PER_S 1.4
#define JUMP_SIZE 1.35
#define SIGN_ACCEPT_S 0.25
#define BEND_CHANGE_S 0.25
#define SHOULDER_WIDTH 0.25   /* of a person who faces the camera, body lengths       */
#define FACING_LENGTH 0.06   /* the feet point clearly to one side                  */
#define BODY_PER_TORSO 2.7   /* shoulder to ankle over shoulder to hip              */
#define BODY_PER_LEG 1.6     /* shoulder to ankle over hip to ankle                 */
#define SEAT_HEIGHT 0.365     /* hips of a seated person above the floor             */
#define LEAST_BODY 0.3       /* shoulder to ankle, metres                           */
#define FRAME_PX 1000.0      /* picture height for kg_fit_body(), any large number  */

static const int LEG_POINT[4] = { KG_L_KNEE, KG_L_ANKLE, KG_L_HEEL, KG_L_FOOT_INDEX };

static double approach(double dt, double tau_s)
{
    return 1.0 - exp(-dt / tau_s);
}

/** The synthetic person in body units; the legs are always complete. */
static void synthetic_points(const kg_figure2d_input_t *input, kg_side_t near_side,
                             kg_vec2_t out[KG_LANDMARK_COUNT], double opacity[KG_LANDMARK_COUNT])
{
    kg_person_options_t options = kg_person_options();
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
    kg_vec2_t front[KG_LANDMARK_COUNT];
    double knee[2];
    kg_fit_t fit;

    options.near_side = near_side;
    options.sitting = input->sitting;
    options.thigh_m = input->thigh_m;
    options.shank_m = input->shank_m;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        knee[s] = input->knees_from_encoders ? input->knee_deg[s] : NAN;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (!isfinite(knee[s])) { /* like the other knee; sitting: at rest */
            knee[s] = input->sitting ? 90.0 : knee[1 - s];
        }
    }
    kg_synthetic_person(knee[KG_LEFT], knee[KG_RIGHT], &options, 1.0, image, world);
    fit = kg_fit_body(image, FRAME_PX, FRAME_PX, 0.0, 1.0, 1.0);
    fit.offset_y -= KG_FIGURE2D_GROUND;
    if (input->sitting) { /* the pelvis rests on the stool, not the feet on the floor */
        fit.offset_y = -FLOOR_Y * FRAME_PX * fit.scale;
    }
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = kg_apply_fit(kg_vec2(image[i].x * FRAME_PX, image[i].y * FRAME_PX), fit);
        opacity[i] = 1.0;
    }
    if (input->from_front && kg_front_points(world, front)) { /* the heights stay */
        for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
            out[i].x = front[i].x * (0.8 / SCENE_HEIGHT) * FRAME_PX * fit.scale;
        }
    }
}

/** What one picture says about the place and the size of the person. */
typedef struct {
    bool usable[KG_LANDMARK_COUNT];
    bool found; /**< Enough of a person to follow */
    bool leg[2];
    kg_vec2_t point[KG_LANDMARK_COUNT]; /**< Picture heights */
    kg_vec2_t center;
    double size;      /**< Body length, picture heights */
    double body_size; /**< The same in the unit of point: metres in the view from the front */
} picture_t;

/** Shoulder to ankle in metres: seen from the front, bent legs look shorter than they are. */
static double body_metres(const kg_landmark_t *world, const picture_t *picture)
{
    static const int CHAIN[4] = { KG_L_SHOULDER, KG_L_HIP, KG_L_KNEE, KG_L_ANKLE };
    double longest = 0.0;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        double sum = 0.0;

        for (int k = 0; k < 3; k++) {
            const kg_landmark_t *a = &world[CHAIN[k] + s];
            const kg_landmark_t *b = &world[CHAIN[k + 1] + s];

            sum += sqrt((a->x - b->x) * (a->x - b->x) + (a->y - b->y) * (a->y - b->y)
                        + (a->z - b->z) * (a->z - b->z));
        }
        if (picture->leg[s] || !(picture->leg[KG_LEFT] || picture->leg[KG_RIGHT])) {
            longest = fmax(longest, sum);
        }
    }
    return longest;
}

/** Replaces the points of the picture by the person seen from the front. */
static bool turn_picture(const kg_figure2d_input_t *input, picture_t *picture)
{
    if (input->world == NULL || !kg_front_points(input->world, picture->point)) {
        return false;
    }
    picture->body_size = body_metres(input->world, picture);
    return picture->body_size > LEAST_BODY && isfinite(picture->body_size);
}

static void read_picture(kg_figure2d_t *figure, const kg_figure2d_input_t *input,
                         picture_t *picture)
{
    const kg_landmark_t *image = input->image;
    double torso = 0.0;
    double body = 0.0;
    double leg = 0.0;
    int sides = 0;

    picture->center = kg_vec2(0.0, 0.0);
    kg_image_points(image, input->aspect, 1.0, picture->point);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        figure->gate[i] =
            image[i].visibility >= (figure->gate[i] ? VISIBILITY_OFF : VISIBILITY_ON);
        picture->usable[i] = figure->gate[i] && image[i].x >= EDGE_MARGIN
                             && image[i].x <= 1.0 - EDGE_MARGIN && image[i].y >= EDGE_MARGIN
                             && image[i].y <= 1.0 - EDGE_MARGIN;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const kg_vec2_t shoulder = picture->point[KG_L_SHOULDER + s];
        const kg_vec2_t hip = picture->point[KG_L_HIP + s];
        const kg_vec2_t knee = picture->point[KG_L_KNEE + s];
        const bool sees_torso =
            picture->usable[KG_L_SHOULDER + s] && picture->usable[KG_L_HIP + s];

        picture->leg[s] = picture->usable[KG_L_HIP + s] && picture->usable[KG_L_KNEE + s]
                          && picture->usable[KG_L_ANKLE + s]
                          && isfinite(length(picture->point[KG_L_HEEL + s]))
                          && isfinite(length(picture->point[KG_L_FOOT_INDEX + s]));
        const double limb =
            picture->leg[s]
                ? length(sub(knee, hip)) + length(sub(picture->point[KG_L_ANKLE + s], knee))
                : 0.0;

        leg = fmax(leg, limb);
        if (sees_torso) {
            const double spine = length(sub(shoulder, hip));

            sides++;
            torso += spine;
            picture->center = add(picture->center, scale(add(shoulder, hip), 0.5));
            if (picture->leg[s]) {
                body = fmax(body, spine + limb);
            }
        }
    }
    picture->center = sides > 0 ? scale(picture->center, 1.0 / sides) : kg_vec2(NAN, NAN);
    if (sides > 0) {
        picture->size = body > 0.0 ? body : torso / sides * BODY_PER_TORSO;
    } else {
        picture->size = leg * BODY_PER_LEG;
    }
    picture->body_size = picture->size;
    picture->found = picture->size > 0.05 && isfinite(picture->size);
}

static bool is_near(const kg_figure2d_t *figure, const picture_t *picture, kg_vec2_t center,
                    double size, double since)
{
    const double dt = kg_clamp(figure->presence.clock - since, 0.0, 0.2);

    return picture->size <= size * JUMP_SIZE && size <= picture->size * JUMP_SIZE
           && !(length(sub(picture->center, center)) /* NaN: no torso to compare */
                > (JUMP_LENGTHS + JUMP_LENGTHS_PER_S * dt) * size);
}

/** Follows somebody new; returns how long they have been there. */
static double follow_candidate(kg_figure2d_t *figure, const picture_t *picture)
{
    const double clock = figure->presence.clock;

    if (!(clock - figure->candidate_last <= figure->presence.stale_s)
        || !is_near(figure, picture, figure->candidate_center, figure->candidate_size,
                    figure->candidate_last)) {
        figure->candidate_since = clock;
    }
    figure->candidate_center = picture->center;
    figure->candidate_size = picture->size;
    figure->candidate_last = clock;
    return clock - figure->candidate_since;
}

/** Puts the picture on the stage: body length 1, hips in the middle. */
static void update_fit(kg_figure2d_t *figure, const picture_t *picture, double factor)
{
    kg_vec2_t hip = scale(add(picture->point[KG_L_HIP], picture->point[KG_R_HIP]), 0.5);
    kg_fit_t next;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (!picture->usable[KG_L_HIP + s] && picture->usable[KG_R_HIP - s]) {
            hip = picture->point[KG_R_HIP - s];
        }
    }
    next.scale = 1.0 / picture->body_size;
    next.offset_x = -hip.x * next.scale;
    next.offset_y = figure->fit.offset_y;
    figure->fit = kg_blend_fit(&figure->fit, next, factor);
}

/**
 * Puts the lowest foot on the floor. Seated the hips count too: a person who stretches both
 * legs would sink into the floor. Not the hips alone: the person may still be standing.
 */
static void update_floor(kg_figure2d_t *figure, bool sitting, double factor)
{
    double lowest = -INFINITY;
    double step;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        lowest = fmax(lowest, figure->live[KG_L_HIP + s].y + (sitting ? SEAT_HEIGHT : 0.0));
        for (int k = 1; k < 4; k++) {
            lowest = fmax(lowest, figure->live[LEG_POINT[k] + s].y);
        }
    }
    step = -lowest * factor;
    figure->fit.offset_y += step;
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        figure->live[i].y += step;
    }
}

/** Keeps the side to which a knee bends until the other one lasts for a while. */
static void update_sign(kg_figure2d_t *figure, int s, const kg_vec2_t *point)
{
    kg_figure2d_leg_t *leg = &figure->leg[s];
    const int sign = kg_bend_sign(point[KG_L_HIP + s], point[KG_L_KNEE + s],
                                  point[KG_L_ANKLE + s], point[KG_L_HEEL + s],
                                  point[KG_L_FOOT_INDEX + s]);

    if (sign == leg->sign) {
        leg->sign_since = NAN;
    } else if (isnan(leg->sign_since)) {
        leg->sign_since = figure->presence.clock;
    } else if (figure->presence.clock - leg->sign_since >= SIGN_ACCEPT_S) {
        leg->sign = sign;
        leg->sign_since = NAN;
    }
}

/** A hidden leg keeps its shape for a moment and then copies the other one. */
static void update_legs(kg_figure2d_t *figure, const picture_t *picture,
                        const kg_vec2_t *point, const kg_vec2_t *rest, double dt, bool first)
{
    const double clock = figure->presence.clock;
    double other_seen[2];

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        kg_figure2d_leg_t *leg = &figure->leg[s];

        leg->seen = picture->leg[s];
        if (leg->seen) {
            leg->last_seen = clock;
            for (int k = 0; k < 4; k++) {
                leg->offset[k] = sub(point[LEG_POINT[k] + s], point[KG_L_HIP + s]);
            }
            update_sign(figure, s, point);
        }
        other_seen[1 - s] = leg->last_seen;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        kg_figure2d_leg_t *leg = &figure->leg[s];
        const bool copy = clock - other_seen[s] < LEG_HOLD_S;
        const bool own = clock - leg->last_seen < LEG_HOLD_S;
        double weight;
        kg_vec2_t hip = point[KG_L_HIP + s];

        if (first) {
            leg->weight = own ? 1.0 : 0.0;
        } else {
            leg->weight = kg_clamp(leg->weight + (own ? dt : -dt) / LEG_BLEND_S, 0.0, 1.0);
        }
        weight = leg->weight * leg->weight * (3.0 - 2.0 * leg->weight);
        if (!picture->usable[KG_L_HIP + s] && picture->usable[KG_R_HIP - s]) {
            hip = point[KG_R_HIP - s];
        }
        figure->live[KG_L_HIP + s] = hip;
        for (int k = 0; k < 4; k++) {
            const kg_vec2_t target =
                copy ? figure->leg[1 - s].offset[k]
                     : sub(rest[LEG_POINT[k] + s], rest[KG_L_HIP + s]);

            leg->fallback[k] = first ? target
                                     : mix(leg->fallback[k], target, approach(dt, FALLBACK_TAU_S));
            figure->live[LEG_POINT[k] + s] =
                add(hip, weight > 0.0 ? mix(leg->fallback[k], leg->offset[k], weight)
                                      : leg->fallback[k]);
            figure->live_opacity[LEG_POINT[k] + s] = 1.0;
        }
        figure->live_opacity[KG_L_HIP + s] = 1.0;
        if (weight <= 0.0) {
            leg->sign = copy ? figure->leg[1 - s].sign : leg->sign;
        }
    }
}

/** 1 for a person who faces the camera or turns the back to it, 0 from the side. */
static double frontness(const kg_vec2_t *point)
{
    const double width = fabs(point[KG_L_SHOULDER].x - point[KG_R_SHOULDER].x) / SHOULDER_WIDTH;
    const double u = kg_clamp((width - 0.6) / 0.3, 0.0, 1.0);

    return u * u * (3.0 - 2.0 * u);
}

static void follow_picture(kg_figure2d_t *figure, const kg_figure2d_input_t *input,
                           const picture_t *picture, const kg_vec2_t *rest)
{
    const bool first = isnan(figure->fit_clock);
    const double dt = first ? 0.0 : figure->presence.clock - figure->fit_clock;
    const double factor = first ? 1.0 : approach(dt, FIT_TAU_S);
    kg_vec2_t point[KG_LANDMARK_COUNT];
    double feet = 0.0;

    update_fit(figure, picture, factor);
    figure->fit_clock = figure->presence.clock;
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        const double target = picture->usable[i] ? 1.0 : 0.0;

        /* The hand is smoothed against its wrist, everything else in the picture. */
        const bool finger = i >= FIRST_FINGER && i <= LAST_FINGER;
        const kg_vec2_t origin =
            finger ? picture->point[KG_L_WRIST + (i - FIRST_FINGER) % 2] : kg_vec2(0.0, 0.0);
        const kg_vec2_t base = finger ? point[KG_L_WRIST + (i - FIRST_FINGER) % 2]
                                      : kg_vec2(figure->fit.offset_x, figure->fit.offset_y);

        point[i] = scale(sub(picture->point[i], origin), figure->fit.scale);
        if (isfinite(point[i].x) && isfinite(point[i].y)) {
            point[i].x = kg_one_euro_update_dt(&figure->smooth[i][0], point[i].x, dt);
            point[i].y = kg_one_euro_update_dt(&figure->smooth[i][1], point[i].y, dt);
            point[i] = add(point[i], base);
            if (isfinite(point[i].x) && isfinite(point[i].y)) {
                figure->live[i] = point[i];
            }
        }
        figure->live_opacity[i] +=
            (target - figure->live_opacity[i]) * (first ? 1.0 : approach(dt, FADE_TAU_S));
    }
    update_legs(figure, picture, point, rest, dt, first);
    update_floor(figure, input->sitting, factor);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (picture->leg[s]) {
            feet += point[KG_L_FOOT_INDEX + s].x - point[KG_L_HEEL + s].x;
        }
    }
    if (!input->from_front && fabs(feet) > FACING_LENGTH) {
        figure->near_seen = feet > 0.0 ? KG_RIGHT : KG_LEFT;
    }
    if (picture->usable[KG_L_SHOULDER] && picture->usable[KG_R_SHOULDER]) {
        figure->front_seen = frontness(point);
    }
    figure->center = isfinite(picture->center.x) ? picture->center : figure->center;
    figure->size = picture->size;
}

static void forget_person(kg_figure2d_t *figure)
{
    figure->fit = (kg_fit_t){ 1.0, 0.0, 0.0 };
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        for (int k = 0; k < 2; k++) {
            kg_one_euro_init(&figure->smooth[i][k], SMOOTH_CUTOFF_HZ,
                             i >= FIRST_FINGER && i <= LAST_FINGER ? FINGER_BETA : SMOOTH_BETA,
                             SMOOTH_D_CUTOFF_HZ, KG_ONE_EURO_HOLD);
        }
    }
    figure->fit_clock = NAN;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        figure->leg[s].last_seen = NAN;
        figure->leg[s].sign_since = NAN;
    }
}

/** Judges a frame and follows it if it can be trusted. */
static kg_frame_quality_t take_person(kg_figure2d_t *figure, const kg_figure2d_input_t *input,
                                      const kg_vec2_t *rest, bool *accepted)
{
    const bool tracking = figure->presence.state == KG_BODY_TRACKING;
    picture_t picture;

    if (input->image == NULL || !(input->aspect > 0.0) || !isfinite(input->aspect)) {
        return KG_FRAME_BAD;
    }
    memset(&picture, 0, sizeof(picture));
    read_picture(figure, input, &picture);
    if (!picture.found) {
        return KG_FRAME_BAD;
    }
    if (!tracking || isnan(figure->fit_clock)) {
        if (follow_candidate(figure, &picture) <= 0.0) {
            figure->presence.good_since = NAN; /* the good frames must show one person */
            forget_person(figure);
            for (int s = KG_LEFT; s <= KG_RIGHT; s++) { /* no waiting for the first sign */
                figure->leg[s].sign_since = -INFINITY;
            }
        }
    } else if (!is_near(figure, &picture, figure->center, figure->size, figure->fit_clock)) {
        if (follow_candidate(figure, &picture) < JUMP_ACCEPT_S) {
            return KG_FRAME_FROZEN;
        }
        forget_person(figure);
        *accepted = true;
    } else {
        figure->candidate_last = NAN; /* the known person is back */
    }
    if (input->from_front && !turn_picture(input, &picture)) {
        return KG_FRAME_BAD;
    }
    follow_picture(figure, input, &picture, rest);
    return KG_FRAME_GOOD;
}

void kg_figure2d_init(kg_figure2d_t *figure)
{
    memset(figure, 0, sizeof(*figure));
    kg_presence_init(&figure->presence);
    kg_figure2d_reset(figure);
}

/** Side to which the knees of the synthetic person bend. */
static int synthetic_sign(const kg_figure2d_t *figure)
{
    return figure->near_side == KG_RIGHT ? 1 : -1;
}

kg_side_t kg_figure2d_near(const kg_figure2d_t *figure)
{
    const kg_body_state_t state = figure->presence.state;

    return state == KG_BODY_TRACKING || state == KG_BODY_HOLD ? figure->near_shown
                                                              : figure->near_side;
}

/** Turns the shown knees towards the side of the current pose. */
static void update_bend(kg_figure2d_t *figure, double dt)
{
    const double step = figure->primed ? dt / BEND_CHANGE_S : 2.0;
    double front = 0.0;

    if (figure->presence.state == KG_BODY_HOLD) {
        return;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const int seen = figure->presence.state == KG_BODY_TRACKING ? figure->leg[s].sign
                                                                    : synthetic_sign(figure);
        const int outwards = s == KG_LEFT ? 1 : -1; /* the left knee is on the right */
        const int sign = figure->from_front ? outwards : seen;

        figure->bend[s] =
            kg_clamp(sign, figure->bend[s] - 2.0 * step, figure->bend[s] + 2.0 * step);
    }
    if (figure->from_front) {
        front = 1.0;
    } else if (figure->presence.state == KG_BODY_TRACKING) {
        front = figure->front_seen;
    }
    figure->front = kg_clamp(front, figure->front - step, figure->front + step);
}

void kg_figure2d_reset(kg_figure2d_t *figure)
{
    const kg_figure2d_input_t input = { .camera = KG_CAMERA_OFF };

    kg_presence_reset(&figure->presence);
    figure->primed = false;
    figure->knee_source = 0;
    figure->from_front = false;
    figure->near_side = KG_LEFT;
    figure->near_seen = KG_LEFT;
    figure->near_shown = KG_LEFT;
    figure->candidate_last = NAN;
    figure->seat = 0.0;
    figure->front = 0.0;
    figure->front_seen = 0.0;
    memset(figure->gate, 0, sizeof(figure->gate));
    forget_person(figure);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        figure->leg[s].sign = synthetic_sign(figure);
        figure->bend[s] = figure->leg[s].sign;
    }
    synthetic_points(&input, figure->near_side, figure->point, figure->opacity);
}

static kg_frame_quality_t take_camera(kg_figure2d_t *figure, const kg_figure2d_input_t *input,
                                      const kg_vec2_t *rest, bool *accepted)
{
    switch (input->camera) {
    case KG_CAMERA_OFF:
        return KG_FRAME_OFF;
    case KG_CAMERA_PERSON:
        return take_person(figure, input, rest, accepted);
    case KG_CAMERA_NO_PERSON:
        return KG_FRAME_BAD;
    case KG_CAMERA_NO_NEW_FRAME:
    default:
        return KG_FRAME_NONE;
    }
}

void kg_figure2d_update(kg_figure2d_t *figure, const kg_figure2d_input_t *input)
{
    const double dt = kg_presence_advance(&figure->presence, input->t);
    kg_vec2_t rest[KG_LANDMARK_COUNT];
    double rest_opacity[KG_LANDMARK_COUNT];
    bool accepted = false;
    bool entered;
    bool tracking;
    double weight;
    double seat;
    int source = input->sitting ? 4 : 0;

    if (input->from_front != figure->from_front) {
        /* The points of the old view say nothing about the new one: start again and
         * glide there. The source changes too, which starts the blend below. */
        figure->from_front = input->from_front;
        figure->knee_source = -1;
        figure->front_seen = 0.0;
        forget_person(figure);
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        source |= input->knees_from_encoders && isfinite(input->knee_deg[s]) ? 1 << s : 0;
    }
    synthetic_points(input, figure->near_side, rest, rest_opacity);
    entered = kg_presence_update(&figure->presence,
                                 take_camera(figure, input, rest, &accepted));
    if (entered && figure->presence.state == KG_BODY_RETURN) {
        /* look to the same side as the person who was there */
        figure->near_side = figure->near_shown;
        synthetic_points(input, figure->near_side, rest, rest_opacity);
    }
    if (figure->primed && (accepted || source != figure->knee_source)) {
        kg_presence_restart_blend(&figure->presence);
        entered = true;
    }
    figure->knee_source = source;
    if (entered) {
        memcpy(figure->from, figure->point, sizeof(figure->from));
        memcpy(figure->from_opacity, figure->opacity, sizeof(figure->from_opacity));
    }
    tracking = figure->presence.state == KG_BODY_TRACKING;
    weight = kg_presence_blend(&figure->presence);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        const kg_vec2_t target = tracking ? figure->live[i] : rest[i];
        const double opacity = tracking ? figure->live_opacity[i] : rest_opacity[i];

        figure->point[i] = weight >= 1.0 ? target : mix(figure->from[i], target, weight);
        figure->opacity[i] =
            weight >= 1.0 ? opacity
                          : figure->from_opacity[i] + (opacity - figure->from_opacity[i]) * weight;
    }
    if (tracking) {
        figure->near_shown = figure->near_seen;
    }
    update_bend(figure, dt);
    seat = input->sitting && (figure->presence.state == KG_BODY_REST
                              || figure->presence.state == KG_BODY_RETURN)
               ? 1.0
               : 0.0;
    figure->seat = figure->primed
                       ? kg_clamp(seat, figure->seat - dt / LEG_BLEND_S,
                                  figure->seat + dt / LEG_BLEND_S)
                       : seat;
    figure->primed = true;
}

/* ------------------------------------------------------------- the drawing */

static bool covers(kg_vec2_t tag, kg_size2_t size, kg_vec2_t knee, double margin)
{
    return fabs(tag.x - knee.x) < size.width / 2.0 + margin
           && fabs(tag.y - knee.y) < size.height / 2.0 + margin;
}

/** The nearest places where the tags cover neither knee, nor the head if @p head is true. */
static bool find_tag_places(kg_figure2d_drawing_t *out, const kg_figure2d_view_t *view,
                            kg_box_t box, bool head)
{
    /* straight on first, then to both sides: the way past the head is shorter there */
    static const double turns[5][2] = { { 1.0, 0.0 },
                                        { 0.819, 0.574 },
                                        { 0.819, -0.574 },
                                        { 0.342, 0.940 },
                                        { 0.342, -0.940 } };
    kg_leg_drawing_t *leg = out->leg;
    const kg_vec2_t start[2] = { leg[KG_LEFT].tag, leg[KG_RIGHT].tag };
    const kg_vec2_t ahead = direction(kg_vec2(0.0, 0.0), add(sub(start[0], leg[KG_LEFT].knee),
                                                             sub(start[1], leg[KG_RIGHT].knee)));
    const double margin = view->tag_distance / 2.0;
    const double farthest =
        view->tag.width + view->tag.height + (head ? 2.0 * out->head_radius : 0.0);

    for (double way = 0.0; way <= farthest; way += 1.0) {
        for (int k = 0; k < (head ? 5 : 1); k++) {
            const double c = turns[k][0];
            const double n = turns[k][1];
            const kg_vec2_t step = kg_vec2((ahead.x * c - ahead.y * n) * way,
                                           (ahead.x * n + ahead.y * c) * way);
            bool free = true;

            for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
                const kg_vec2_t to = add(start[s], step);

                leg[s].tag.x = kg_clamp(to.x, view->tag.width / 2.0 + 2.0,
                                        box.width - view->tag.width / 2.0 - 2.0);
                leg[s].tag.y = kg_clamp(to.y, box.top + view->tag.height / 2.0,
                                        box.bottom - view->tag.height / 2.0);
            }
            kg_separate_tags(&leg[KG_LEFT].tag, &leg[KG_RIGHT].tag, view->tag, box);
            for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
                free = free && !covers(leg[s].tag, view->tag, leg[KG_LEFT].knee, margin)
                       && !covers(leg[s].tag, view->tag, leg[KG_RIGHT].knee, margin)
                       && !(head && covers(leg[s].tag, view->tag, out->head, out->head_radius));
            }
            if (free) {
                return true;
            }
        }
    }
    leg[KG_LEFT].tag = start[KG_LEFT];
    leg[KG_RIGHT].tag = start[KG_RIGHT];
    return false;
}

/** Moves the tags apart, and together away from the knees and the head. In a very small
 *  view there may be no room beside the head; the knees matter more. */
static void place_tags(kg_figure2d_drawing_t *out, const kg_figure2d_view_t *view, kg_box_t box)
{
    if (!find_tag_places(out, view, box, true) && !find_tag_places(out, view, box, false)) {
        kg_separate_tags(&out->leg[KG_LEFT].tag, &out->leg[KG_RIGHT].tag, view->tag, box);
    }
}

void kg_figure2d_layout(const kg_figure2d_t *figure, const kg_figure2d_view_t *view,
                        kg_figure2d_drawing_t *out)
{
    const kg_box_t box = { view->width, view->height, view->caption,
                           view->height * KG_FIGURE2D_GROUND - 2.0 };
    kg_vec2_t shoulders;

    /* a narrow view must hold stretched arms and legs */
    out->scale = fmin(view->height * KG_FIGURE2D_FILL, view->width * 0.55);
    out->ground_y = view->height * KG_FIGURE2D_GROUND;
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out->point[i] = kg_vec2(view->width / 2.0 + figure->point[i].x * out->scale,
                                out->ground_y + figure->point[i].y * out->scale);
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        kg_leg_drawing_t *leg = &out->leg[s];
        const kg_vec2_t ankle = out->point[KG_L_ANKLE + s];
        const double camera = view->camera_knee_deg[s];
        const bool from_encoder = isfinite(view->knee_deg[s]);
        const double bend = figure->bend[s];
        const int sign = bend >= 0.0 ? 1 : -1;
        double drawn;
        double shank;

        leg->hip = out->point[KG_L_HIP + s];
        leg->knee = out->point[KG_L_KNEE + s];
        leg->sign = sign;
        shank = length(sub(ankle, leg->knee));
        if (!(shank > 0.0)) {
            shank = 0.95 * length(sub(leg->knee, leg->hip));
        }
        leg->ankle = ankle;
        leg->angle_deg = kg_flexion_towards(leg->hip, leg->knee, ankle);
        drawn = leg->angle_deg;
        /* From the front the bend lies in the depth: the drawing shows no angle. */
        leg->known = from_encoder || isfinite(camera)
                     || (figure->presence.state == KG_BODY_TRACKING && figure->front < 0.5);
        if (from_encoder || isfinite(camera)) {
            leg->angle_deg = from_encoder ? view->knee_deg[s] : camera;
            drawn = leg->angle_deg * fabs(bend);
            leg->ankle = mix(kg_shank_at(leg->hip, leg->knee, drawn, shank, sign), ankle,
                             figure->front);
        }
        leg->heel = add(leg->ankle, sub(out->point[KG_L_HEEL + s], ankle));
        leg->toe = add(leg->ankle, sub(out->point[KG_L_FOOT_INDEX + s], ankle));
        leg->camera = from_encoder && isfinite(camera);
        leg->camera_ankle =
            leg->camera ? mix(kg_shank_at(leg->hip, leg->knee, camera * fabs(bend), shank, sign),
                              ankle, figure->front)
                        : leg->ankle;
        leg->arc = kg_protractor(leg->hip, leg->knee, drawn, view->arc_radius, sign);
        leg->tag =
            mix(kg_knee_tag_at(leg->hip, leg->knee, -1, view->tag_distance, view->tag, box),
                kg_knee_tag_at(leg->hip, leg->knee, 1, view->tag_distance, view->tag, box),
                (bend + 1.0) / 2.0);
    }
    out->front = figure->front;
    shoulders = scale(add(out->point[KG_L_SHOULDER], out->point[KG_R_SHOULDER]), 0.5);
    out->head_radius =
        fmax(0.05 * out->scale, 0.4 * length(sub(out->point[KG_NOSE], shoulders)));
    out->head = scale(add(out->point[KG_NOSE],
                          scale(add(out->point[KG_L_EAR], out->point[KG_R_EAR]), 0.5)),
                      0.5);
    place_tags(out, view, box);
}
