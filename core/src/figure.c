/**
 * @file figure.c
 * @brief Stick figure geometry (see kg/figure.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/figure.h"

#include <math.h>

#define DEFAULT_YAW_DEG 35.0
#define DEFAULT_PITCH_DEG 12.0
#define MIN_PITCH_DEG (-10.0) /* stay above the floor */
#define MAX_PITCH_DEG 75.0
#define MIN_ZOOM 0.4
#define MAX_ZOOM 3.0
#define PERSPECTIVE_DISTANCE 7.0 /* of the camera, in body units: larger = flatter */

static const kg_vec3_t DOWN = { 0.0, 1.0, 0.0 };
static const kg_leg_lengths_t FIGURE_LEG = { KG_FIGURE_THIGH, KG_FIGURE_SHANK, KG_FIGURE_FOOT };

/* --------------------------------------------------- one leg, side view */

static kg_point_t rotated(kg_point_t v, double deg)
{
    double c = cos(deg * KG_RAD_PER_DEG);
    double s = sin(deg * KG_RAD_PER_DEG);

    return (kg_point_t){ v.x * c - v.y * s, v.x * s + v.y * c };
}

static kg_point_t moved(kg_point_t from, kg_point_t direction, double length)
{
    return (kg_point_t){ from.x + length * direction.x, from.y + length * direction.y };
}

kg_leg_points_t kg_leg_points(kg_point_t hip, kg_leg_lengths_t lengths, double knee_deg,
                              double ankle_deg, bool sitting)
{
    const kg_point_t thigh = { sitting ? 1.0 : 0.0, sitting ? 0.0 : 1.0 };
    const kg_point_t shank = rotated(thigh, isfinite(knee_deg) ? knee_deg : 0.0);
    const kg_point_t foot = rotated(shank, -90.0 - (isfinite(ankle_deg) ? ankle_deg : 0.0));
    kg_leg_points_t leg;

    leg.hip = hip;
    leg.knee = moved(leg.hip, thigh, lengths.thigh);
    leg.ankle = moved(leg.knee, shank, lengths.shank);
    leg.toe = moved(leg.ankle, foot, lengths.foot);
    return leg;
}

double kg_distance_to_segment(kg_point_t p, kg_point_t a, kg_point_t b)
{
    double dx = b.x - a.x;
    double dy = b.y - a.y;
    double length_squared = dx * dx + dy * dy;
    double along = 0.0;

    if (length_squared > 0.0) {
        along = kg_clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length_squared, 0.0, 1.0);
    }
    return hypot(p.x - (a.x + along * dx), p.y - (a.y + along * dy));
}

/* ------------------------------------------------------------------ poses */

/** Unit vector from one point of the side view to another. */
static kg_vec3_t direction(kg_point_t from, kg_point_t to)
{
    return kg_vec3_unit(kg_vec3(to.x - from.x, to.y - from.y, 0.0), DOWN);
}

kg_pose_t kg_encoder_pose(const double knee_deg[2], const double ankle_deg[2], bool sitting)
{
    const kg_point_t origin = { 0.0, 0.0 };
    kg_pose_t pose;

    pose.up = kg_vec3(0.0, -1.0, 0.0);
    pose.lateral = kg_vec3(0.0, 0.0, 1.0);
    pose.nose = kg_vec3_unit(kg_vec3(KG_FIGURE_HEAD_RADIUS - 0.01, 0.03, 0.0), DOWN);
    for (int side = KG_LEFT; side <= KG_RIGHT; side++) {
        kg_leg_points_t leg = kg_leg_points(origin, FIGURE_LEG, knee_deg[side], ankle_deg[side],
                                            sitting);

        pose.thigh[side] = direction(leg.hip, leg.knee);
        pose.shank[side] = direction(leg.knee, leg.ankle);
        pose.foot[side] = direction(leg.ankle, leg.toe);
        pose.upper_arm[side] = kg_vec3_unit(kg_vec3(0.05, 0.46, 0.0), DOWN);
        pose.forearm[side] = kg_vec3_unit(kg_vec3(0.16, 0.34, 0.0), DOWN);
    }
    return pose;
}

kg_pose_t kg_standing_pose(void)
{
    const double straight[2] = { 0.0, 0.0 };

    return kg_encoder_pose(straight, straight, false);
}

/** @p from moved by @p length along @p along. */
static kg_vec3_t step(kg_vec3_t from, kg_vec3_t along, double length)
{
    return kg_vec3_add(from, kg_vec3_scale(along, length));
}

kg_joints_t kg_pose_joints(const kg_pose_t *pose)
{
    kg_joints_t joints;

    joints.top = kg_vec3_scale(pose->up, KG_FIGURE_TORSO);
    joints.head = step(joints.top, pose->up, KG_FIGURE_HEAD_RISE);
    joints.nose = step(joints.head, pose->nose, KG_FIGURE_HEAD_RADIUS - 0.005);
    for (int side = KG_LEFT; side <= KG_RIGHT; side++) {
        double sign = side == KG_LEFT ? 1.0 : -1.0;

        joints.shoulder[side] =
            step(joints.top, pose->lateral, sign * KG_FIGURE_SHOULDER_HALF_WIDTH);
        joints.elbow[side] =
            step(joints.shoulder[side], pose->upper_arm[side], KG_FIGURE_UPPER_ARM);
        joints.hand[side] = step(joints.elbow[side], pose->forearm[side], KG_FIGURE_FOREARM);
        joints.hip[side] = kg_vec3_scale(pose->lateral, sign * KG_FIGURE_HIP_HALF_WIDTH);
        joints.knee[side] = step(joints.hip[side], pose->thigh[side], KG_FIGURE_THIGH);
        joints.ankle[side] = step(joints.knee[side], pose->shank[side], KG_FIGURE_SHANK);
        joints.toe[side] = step(joints.ankle[side], pose->foot[side], KG_FIGURE_FOOT);
    }
    return joints;
}

double kg_pose_knee_flexion_deg(const kg_pose_t *pose, kg_side_t side)
{
    return kg_vec3_angle_deg(pose->thigh[side], pose->shank[side]);
}

/** World y (down) of the lowest ankle or toe. */
static double foot_bottom(const kg_pose_t *pose)
{
    const kg_joints_t joints = kg_pose_joints(pose);

    return fmax(fmax(joints.ankle[KG_LEFT].y, joints.toe[KG_LEFT].y),
                fmax(joints.ankle[KG_RIGHT].y, joints.toe[KG_RIGHT].y));
}

double kg_pose_ground_offset(const kg_pose_t *pose)
{
    const kg_pose_t standing = kg_standing_pose();

    return foot_bottom(&standing) - foot_bottom(pose);
}

/* ----------------------------------------------------------- orbit camera */

void kg_orbit_camera_reset_view(kg_orbit_camera_t *camera)
{
    camera->yaw_deg = DEFAULT_YAW_DEG;
    camera->pitch_deg = DEFAULT_PITCH_DEG;
    camera->zoom = 1.0;
}

void kg_orbit_camera_drag(kg_orbit_camera_t *camera, double dx_px, double dy_px,
                          double deg_per_px)
{
    double yaw = fmod(camera->yaw_deg + dx_px * deg_per_px + 180.0, 360.0);

    camera->yaw_deg = (yaw < 0.0 ? yaw + 360.0 : yaw) - 180.0; /* -180 .. 180 */
    camera->pitch_deg =
        kg_clamp(camera->pitch_deg + dy_px * deg_per_px, MIN_PITCH_DEG, MAX_PITCH_DEG);
}

void kg_orbit_camera_zoom(kg_orbit_camera_t *camera, double factor)
{
    camera->zoom = kg_clamp(camera->zoom * factor, MIN_ZOOM, MAX_ZOOM);
}

kg_vec3_t kg_orbit_camera_rotate(const kg_orbit_camera_t *camera, kg_vec3_t v)
{
    double yaw = camera->yaw_deg * KG_RAD_PER_DEG;
    double pitch = camera->pitch_deg * KG_RAD_PER_DEG;
    double x = v.x * cos(yaw) + v.z * sin(yaw);
    double z = -v.x * sin(yaw) + v.z * cos(yaw);

    return kg_vec3(x, v.y * cos(pitch) + z * sin(pitch), -v.y * sin(pitch) + z * cos(pitch));
}

kg_projected_t kg_orbit_camera_project(const kg_orbit_camera_t *camera, kg_vec3_t point)
{
    const kg_vec3_t v = kg_orbit_camera_rotate(camera, kg_vec3_sub(point, camera->pivot));
    kg_projected_t out;
    double pixels;

    out.depth = -v.z; /* the viewer is on the +z side */
    out.scale = PERSPECTIVE_DISTANCE / fmax(0.2, PERSPECTIVE_DISTANCE + out.depth);
    pixels = camera->scale * camera->zoom * out.scale;
    out.screen.x = camera->center.x + v.x * pixels;
    out.screen.y = camera->center.y + v.y * pixels;
    return out;
}

/* ------------------------------------------------- dragging a leg */

typedef struct {
    const kg_orbit_camera_t *camera;
    double z;
    kg_point_t target;
    bool sitting;
} drag_t;

/** Distance on the screen between the ankle at @p knee_deg and the pointer. */
static double drag_error(const drag_t *drag, double knee_deg)
{
    const kg_point_t origin = { 0.0, 0.0 };
    kg_point_t ankle = kg_leg_points(origin, FIGURE_LEG, knee_deg, 0.0, drag->sitting).ankle;
    kg_point_t screen =
        kg_orbit_camera_project(drag->camera, kg_vec3(ankle.x, ankle.y, drag->z)).screen;

    return hypot(screen.x - drag->target.x, screen.y - drag->target.y);
}

/** The first angle with the smallest error among low, low + step, ... */
static double best_angle(const drag_t *drag, double low, double step_deg, int steps)
{
    double best = low;
    double best_error = drag_error(drag, low);

    for (int i = 1; i <= steps; i++) {
        double angle = low + i * step_deg;
        double error = drag_error(drag, angle);

        if (error < best_error) {
            best = angle;
            best_error = error;
        }
    }
    return best;
}

double kg_knee_angle_from_screen(const kg_orbit_camera_t *camera, double z, kg_point_t target,
                                 bool sitting)
{
    const drag_t drag = { camera, z, target, sitting };
    double coarse = best_angle(&drag, 0.0, 1.0, (int)KG_MAX_DRAG_KNEE_DEG);
    double low = fmax(0.0, coarse - 1.0);
    double high = fmin(KG_MAX_DRAG_KNEE_DEG, coarse + 1.0);

    return best_angle(&drag, low, 0.05, (int)lround((high - low) / 0.05));
}
