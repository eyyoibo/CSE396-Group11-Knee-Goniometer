/**
 * @file figure_rig.c
 * @brief Implementation of figure_rig.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "view3d/figure_rig.h"

#include <math.h>
#include <string.h>

#define FULL_TURN (360.0 * KG_RAD_PER_DEG)

/* How far each part of the back leans when the trunk leans by 1: bending forwards starts at the
 * hips and the back stays nearly straight. */
#define PELVIS_LEAN 0.5
#define SPINE_LEAN 1.0
#define CHEST_LEAN 1.2

#define FOOT_LIFT 0.08   /* a foot this far above the floor carries little weight */
#define SEAT_GAP 0.05    /* the same for the pelvis above the stool               */
#define CUSHION 0.015    /* how deep a person sinks into the seat                 */
#define STOOL_DOWN 0.05  /* the stool follows the thighs within these limits      */
#define STOOL_UP 0.08

static double limited(double degrees, double low, double high)
{
    return isfinite(degrees) ? kg_clamp(degrees, low, high) * KG_RAD_PER_DEG : 0.0;
}

/** @p v turned about the x axis. */
static kg_vec3_t turned(kg_vec3_t v, double turn)
{
    const double c = cos(turn);
    const double s = sin(turn);

    return kg_vec3(v.x, c * v.y - s * v.z, s * v.y + c * v.z);
}

/** The turn of a line that hangs straight down at 0. */
static double line_turn(kg_vec3_t from, kg_vec3_t to)
{
    return atan2(from.z - to.z, from.y - to.y);
}

/* ---------------------------------------------------------------- the rig */

/** The joint that moves a vertex most; the toes move with the foot. */
static int main_joint(const kg_model_vertex_t *vertex)
{
    int best = 0;

    for (int k = 1; k < 4; k++) {
        if (vertex->weight[k] > vertex->weight[best]) {
            best = k;
        }
    }
    best = vertex->joint[best];
    return best == KG_JOINT_TOE_L || best == KG_JOINT_TOE_R ? kg_joint_parent(best) : best;
}

static void add_to_outline(kg_rig_outline_t *outline, const double direction[][2], double x,
                           double y, double z)
{
    if (!outline->used) {
        outline->used = true;
        outline->x_low = x;
        outline->x_high = x;
        for (int i = 0; i < KG_RIG_DIRECTIONS; i++) {
            outline->y[i] = y;
            outline->z[i] = z;
        }
        return;
    }
    outline->x_low = fmin(outline->x_low, x);
    outline->x_high = fmax(outline->x_high, x);
    for (int i = 0; i < KG_RIG_DIRECTIONS; i++) {
        if (direction[i][0] * (y - outline->y[i]) + direction[i][1] * (z - outline->z[i]) > 0.0) {
            outline->y[i] = y;
            outline->z[i] = z;
        }
    }
}

/** Lowest point of the outline of @p joint. */
static double lowest(const kg_rig_t *rig, const kg_rig_pose_t *pose, int joint)
{
    const kg_rig_outline_t *outline = &rig->outline[joint];
    const double c = cos(pose->turn[joint]);
    const double s = sin(pose->turn[joint]);
    double low = pose->joint[joint].y;

    if (outline->used) {
        for (int i = 0; i < KG_RIG_DIRECTIONS; i++) {
            low = fmin(low, pose->joint[joint].y + c * outline->y[i] - s * outline->z[i]);
        }
    }
    return low;
}

/** Lowest point of an outline above the seat (z within the stool); +infinity if none is. */
static double lowest_on_seat(const kg_rig_t *rig, const kg_rig_pose_t *pose, int joint,
                             double seat_z)
{
    const kg_rig_outline_t *outline = &rig->outline[joint];
    const double low_z = seat_z - KG_STOOL_RADIUS;
    const double high_z = seat_z + KG_STOOL_RADIUS;
    const double c = cos(pose->turn[joint]);
    const double s = sin(pose->turn[joint]);
    double low = INFINITY;
    double y0;
    double z0;

    if (!outline->used) {
        return low;
    }
    y0 = pose->joint[joint].y + c * outline->y[KG_RIG_DIRECTIONS - 1]
         - s * outline->z[KG_RIG_DIRECTIONS - 1];
    z0 = pose->joint[joint].z + s * outline->y[KG_RIG_DIRECTIONS - 1]
         + c * outline->z[KG_RIG_DIRECTIONS - 1];
    for (int i = 0; i < KG_RIG_DIRECTIONS; i++) {
        const double y1 = pose->joint[joint].y + c * outline->y[i] - s * outline->z[i];
        const double z1 = pose->joint[joint].z + s * outline->y[i] + c * outline->z[i];
        const double step = z1 - z0;

        /* The part of the edge that is above the seat. */
        if (fmin(z0, z1) <= high_z && fmax(z0, z1) >= low_z) {
            const double from = fabs(step) < 1e-9 ? 0.0 : (kg_clamp(z0, low_z, high_z) - z0) / step;
            const double to = fabs(step) < 1e-9 ? 1.0 : (kg_clamp(z1, low_z, high_z) - z0) / step;

            low = fmin(low, fmin(y0 + from * (y1 - y0), y0 + to * (y1 - y0)));
        }
        y0 = y1;
        z0 = z1;
    }
    return low;
}

/** Where the pelvis and the thighs touch the seat. */
static double seat_contact(const kg_rig_t *rig, const kg_rig_pose_t *pose, double seat_z)
{
    return rig->seat_gap
           + fmin(lowest_on_seat(rig, pose, KG_JOINT_PELVIS, seat_z),
                  fmin(lowest_on_seat(rig, pose, KG_JOINT_THIGH_L, seat_z),
                       lowest_on_seat(rig, pose, KG_JOINT_THIGH_R, seat_z)));
}

/* --------------------------------------------------------------- the pose */

/** Joint positions from the turns, with the pelvis where it is in the bind pose. */
static void place_joints(const kg_rig_t *rig, kg_rig_pose_t *pose)
{
    pose->joint[KG_JOINT_PELVIS] = rig->bind[KG_JOINT_PELVIS];
    for (int j = 1; j < KG_JOINT_COUNT; j++) {
        const int parent = kg_joint_parent(j);
        const kg_vec3_t offset = kg_vec3_sub(rig->bind[j], rig->bind[parent]);

        pose->joint[j] = kg_vec3_add(pose->joint[parent], turned(offset, pose->turn[parent]));
    }
}

/** Turn of the line from the hips to the shoulders. */
static double back_turn(const kg_vec3_t *joint)
{
    const kg_vec3_t hips = kg_vec3_add(joint[KG_JOINT_THIGH_L], joint[KG_JOINT_THIGH_R]);
    const kg_vec3_t shoulders =
        kg_vec3_add(joint[KG_JOINT_UPPER_ARM_L], joint[KG_JOINT_UPPER_ARM_R]);

    return line_turn(shoulders, hips);
}

/** Leans the back so that the line from the hips to the shoulders leans by @p lean. */
static void lean_back(const kg_rig_t *rig, kg_rig_pose_t *pose, double lean)
{
    const double upright = back_turn(rig->bind);
    double amount = lean;

    for (int i = 0; i < 6; i++) {
        pose->turn[KG_JOINT_PELVIS] = PELVIS_LEAN * amount;
        pose->turn[KG_JOINT_SPINE] = SPINE_LEAN * amount;
        pose->turn[KG_JOINT_CHEST] = CHEST_LEAN * amount;
        place_joints(rig, pose);
        amount += lean - (back_turn(pose->joint) - upright);
    }
}

static void move(kg_rig_pose_t *pose, double y, double z)
{
    for (int j = 0; j < KG_JOINT_COUNT; j++) {
        pose->joint[j].y += y;
        pose->joint[j].z += z;
    }
}

/** The shift that puts the lowest leg on the floor and keeps the standing foot in place. */
static void floor_shift(const kg_rig_t *rig, const kg_rig_pose_t *pose, bool in_front_of_stool,
                        double *y, double *z)
{
    double low[2];
    double floor;
    double weights = 0.0;
    double sum = 0.0;

    for (int side = 0; side < 2; side++) {
        low[side] = fmin(lowest(rig, pose, KG_JOINT_FOOT_L + side),
                         fmin(lowest(rig, pose, KG_JOINT_SHANK_L + side),
                              lowest(rig, pose, KG_JOINT_THIGH_L + side)));
    }
    floor = fmin(low[0], low[1]);
    for (int side = 0; side < 2; side++) {
        const double weight = exp(-(low[side] - floor) / FOOT_LIFT);
        const double wanted = in_front_of_stool ? rig->seat_ankle_z
                                                : rig->bind[KG_JOINT_FOOT_L + side].z;

        sum += weight * (wanted - pose->joint[KG_JOINT_FOOT_L + side].z);
        weights += weight;
    }
    *y = -floor;
    *z = sum / weights;
}

/** The shift onto the stool; back to that of a standing person as soon as the pelvis is up. */
static void stool_shift(const kg_rig_t *rig, const kg_rig_pose_t *pose, double *y, double *z)
{
    const double pelvis_z = pose->joint[KG_JOINT_PELVIS].z;
    const double seat_y = rig->seat_height - CUSHION;
    const double contact = seat_contact(rig, pose, pelvis_z);
    const double pelvis = lowest_on_seat(rig, pose, KG_JOINT_PELVIS, pelvis_z);
    double feet_y;
    double feet_z;
    double up;

    floor_shift(rig, pose, true, &feet_y, &feet_z);
    /* Up to STOOL_UP the stool follows the person. */
    up = 1.0 - exp(-kg_clamp(pelvis + feet_y - seat_y - STOOL_UP, 0.0, 1.0) / SEAT_GAP);
    *y = feet_y + (1.0 - up) * fmax(0.0, seat_y - contact - feet_y);
    *z = up * feet_z - (1.0 - up) * pelvis_z;
}

static void measure_box(const kg_rig_t *rig, kg_rig_pose_t *pose)
{
    pose->low = kg_vec3(INFINITY, INFINITY, INFINITY);
    pose->high = kg_vec3(-INFINITY, -INFINITY, -INFINITY);
    for (int j = 0; j < KG_JOINT_COUNT; j++) {
        const kg_rig_outline_t *outline = &rig->outline[j];
        const double c = cos(pose->turn[j]);
        const double s = sin(pose->turn[j]);

        if (!outline->used) {
            continue;
        }
        pose->low.x = fmin(pose->low.x, outline->x_low);
        pose->high.x = fmax(pose->high.x, outline->x_high);
        for (int i = 0; i < KG_RIG_DIRECTIONS; i++) {
            const double y = pose->joint[j].y + c * outline->y[i] - s * outline->z[i];
            const double z = pose->joint[j].z + s * outline->y[i] + c * outline->z[i];

            pose->low.y = fmin(pose->low.y, y);
            pose->high.y = fmax(pose->high.y, y);
            pose->low.z = fmin(pose->low.z, z);
            pose->high.z = fmax(pose->high.z, z);
        }
    }
}

static void turn_joints(const kg_rig_t *rig, const kg_side_angles_t *angles, kg_rig_pose_t *pose)
{
    const double lean = limited(angles->trunk, -60.0, 110.0);
    const double head = lean + limited(angles->head, -60.0, 60.0);

    for (int side = 0; side < 2; side++) {
        const double thigh = -limited(angles->hip[side], -60.0, 150.0);
        const double shank = thigh + limited(angles->knee[side], -10.0, 165.0);
        const double foot = shank - limited(angles->ankle[side], -80.0, 60.0);
        const double arm = -limited(angles->shoulder[side], -90.0, 190.0);
        const double forearm = arm - limited(angles->elbow[side], -10.0, 160.0);
        const double hand = forearm - limited(angles->wrist[side], -90.0, 90.0);

        pose->turn[KG_JOINT_THIGH_L + side] = thigh - rig->thigh_tilt[side];
        pose->turn[KG_JOINT_SHANK_L + side] = shank - rig->shank_tilt[side];
        pose->turn[KG_JOINT_FOOT_L + side] = foot;
        pose->turn[KG_JOINT_TOE_L + side] = foot;
        pose->turn[KG_JOINT_UPPER_ARM_L + side] = arm;
        pose->turn[KG_JOINT_FOREARM_L + side] = forearm;
        pose->turn[KG_JOINT_HAND_L + side] = hand;
    }
    pose->turn[KG_JOINT_NECK] = 0.0;
    pose->turn[KG_JOINT_HEAD] = 0.0;
    lean_back(rig, pose, lean);
    pose->turn[KG_JOINT_NECK] = 0.5 * (pose->turn[KG_JOINT_CHEST] + head);
    pose->turn[KG_JOINT_HEAD] = head;
    place_joints(rig, pose);
}

void kg_rig_pose(const kg_rig_t *rig, const kg_side_angles_t *angles, double sitting,
                 kg_rig_pose_t *pose)
{
    const double seated = kg_clamp(sitting, 0.0, 1.0);
    double y;
    double z;
    double stool_y = 0.0;
    double stool_z = 0.0;

    memset(pose, 0, sizeof(*pose));
    turn_joints(rig, angles, pose);
    floor_shift(rig, pose, false, &y, &z);
    pose->stool_height = rig->seat_height;
    if (seated > 0.0) {
        stool_shift(rig, pose, &stool_y, &stool_z);
        pose->stool_height =
            kg_clamp(stool_y + seat_contact(rig, pose, pose->joint[KG_JOINT_PELVIS].z) + CUSHION,
                     rig->seat_height - STOOL_DOWN, rig->seat_height + STOOL_UP);
    }
    move(pose, y + seated * (stool_y - y), z + seated * (stool_z - z));
    measure_box(rig, pose);
}

void kg_rig_bend_knee(const kg_rig_t *rig, kg_rig_pose_t *pose, kg_side_t side, double knee_deg)
{
    const int thigh = KG_JOINT_THIGH_L + side;
    const int shank = KG_JOINT_SHANK_L + side;
    const int foot = KG_JOINT_FOOT_L + side;
    const int toe = KG_JOINT_TOE_L + side;
    const double ankle = pose->turn[foot] - pose->turn[shank];

    pose->turn[shank] = pose->turn[thigh] + rig->thigh_tilt[side] - rig->shank_tilt[side]
                        + limited(knee_deg, -10.0, 165.0);
    pose->turn[foot] = pose->turn[shank] + ankle;
    pose->turn[toe] = pose->turn[foot];
    pose->joint[foot] =
        kg_vec3_add(pose->joint[shank],
                    turned(kg_vec3_sub(rig->bind[foot], rig->bind[shank]), pose->turn[shank]));
    pose->joint[toe] =
        kg_vec3_add(pose->joint[foot],
                    turned(kg_vec3_sub(rig->bind[toe], rig->bind[foot]), pose->turn[foot]));
}

/**
 * The outlines turn stiffly with their joints, but where the thigh meets the pelvis the
 * surface stretches and stays higher. Measures by how much, in a seated @p pose. A few
 * vertices may be lower: a loose thread must not lift the person off the stool.
 */
static double measure_seat_gap(const kg_rig_t *rig, const kg_character_model_t *model,
                               const kg_rig_pose_t *pose)
{
    enum { STEPS = 150 }; /* millimetres */
    const double seat_z = pose->joint[KG_JOINT_PELVIS].z;
    const double contact = seat_contact(rig, pose, seat_z);
    float skin[KG_JOINT_COUNT][4];
    int count[STEPS] = { 0 };
    int total = 0;
    int below = 0;
    int step = 0;

    if (!isfinite(contact)) {
        return 0.0;
    }
    kg_rig_skin(rig, pose, skin);
    for (int i = 0; i < model->vertex_count; i++) {
        const int joint = main_joint(&model->vertex[i]);
        const kg_vec3_t p = kg_rig_vertex((const float(*)[4])skin, &model->vertex[i]);

        if ((joint == KG_JOINT_PELVIS || joint == KG_JOINT_THIGH_L || joint == KG_JOINT_THIGH_R)
            && fabs(p.z - seat_z) <= KG_STOOL_RADIUS && p.y < contact + 0.001 * STEPS) {
            count[(int)kg_clamp((p.y - contact) * 1000.0, 0.0, STEPS - 1)]++;
            total++;
        }
    }
    while (step < STEPS - 1 && below + count[step] <= total / 100) {
        below += count[step];
        step++;
    }
    return total > 0 ? 0.001 * step : 0.0;
}

void kg_rig_init(kg_rig_t *rig, const kg_character_model_t *model)
{
    kg_side_angles_t angles;
    kg_rig_pose_t pose;
    double direction[KG_RIG_DIRECTIONS][2];

    for (int i = 0; i < KG_RIG_DIRECTIONS; i++) {
        direction[i][0] = cos(FULL_TURN * i / KG_RIG_DIRECTIONS);
        direction[i][1] = sin(FULL_TURN * i / KG_RIG_DIRECTIONS);
    }
    memset(rig, 0, sizeof(*rig));
    for (int j = 0; j < KG_JOINT_COUNT; j++) {
        rig->bind[j] = kg_vec3(model->joint[j][0], model->joint[j][1], model->joint[j][2]);
    }
    for (int i = 0; i < model->vertex_count; i++) {
        const kg_model_vertex_t *vertex = &model->vertex[i];
        const int joint = main_joint(vertex);

        add_to_outline(&rig->outline[joint], (const double(*)[2])direction, vertex->position[0],
                       vertex->position[1] - rig->bind[joint].y,
                       vertex->position[2] - rig->bind[joint].z);
    }
    for (int side = 0; side < 2; side++) {
        const kg_vec3_t knee = rig->bind[KG_JOINT_SHANK_L + side];

        rig->thigh_tilt[side] = line_turn(rig->bind[KG_JOINT_THIGH_L + side], knee);
        rig->shank_tilt[side] = line_turn(knee, rig->bind[KG_JOINT_FOOT_L + side]);
    }

    memset(&angles, 0, sizeof(angles));
    kg_rig_pose(rig, &angles, 0.0, &pose);
    rig->height = pose.high.y;

    /* The stool: level thighs, upright shanks, both feet on the floor. */
    for (int side = 0; side < 2; side++) {
        angles.hip[side] = 90.0;
        angles.knee[side] = 90.0;
    }
    kg_rig_pose(rig, &angles, 0.0, &pose);
    rig->seat_ankle_z = 0.5 * (pose.joint[KG_JOINT_FOOT_L].z + pose.joint[KG_JOINT_FOOT_R].z)
                        - pose.joint[KG_JOINT_PELVIS].z;
    rig->seat_gap = measure_seat_gap(rig, model, &pose);
    rig->seat_height = seat_contact(rig, &pose, pose.joint[KG_JOINT_PELVIS].z) + CUSHION;
    if (!isfinite(rig->seat_height)) {
        rig->seat_height = pose.joint[KG_JOINT_THIGH_L].y; /* a character without a surface */
    }
}

/* ---------------------------------------------------------- the surface */

void kg_rig_skin(const kg_rig_t *rig, const kg_rig_pose_t *pose, float skin[KG_JOINT_COUNT][4])
{
    for (int j = 0; j < KG_JOINT_COUNT; j++) {
        const kg_vec3_t shift = kg_vec3_sub(pose->joint[j], turned(rig->bind[j], pose->turn[j]));

        skin[j][0] = (float)cos(pose->turn[j]);
        skin[j][1] = (float)sin(pose->turn[j]);
        skin[j][2] = (float)shift.y;
        skin[j][3] = (float)shift.z;
    }
}

kg_vec3_t kg_rig_vertex(const float skin[KG_JOINT_COUNT][4], const kg_model_vertex_t *vertex)
{
    const double y = vertex->position[1];
    const double z = vertex->position[2];
    double m[4] = { 0.0, 0.0, 0.0, 0.0 };

    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < 4; i++) {
            m[i] += vertex->weight[k] / 255.0 * skin[vertex->joint[k]][i];
        }
    }
    return kg_vec3(vertex->position[0], m[0] * y - m[1] * z + m[2], m[1] * y + m[0] * z + m[3]);
}
