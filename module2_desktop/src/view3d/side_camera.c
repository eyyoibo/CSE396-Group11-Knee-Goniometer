/**
 * @file side_camera.c
 * @brief Implementation of side_camera.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "view3d/side_camera.h"

#include <math.h>
#include <string.h>

#define NEAR_PLANE 1.0
#define FAR_PLANE 40.0
#define KG_PI (180.0 * KG_RAD_PER_DEG)

/* The room that is always in the picture, metres. */
#define ROOM_BELOW 0.13
#define ROOM_ABOVE 0.08
#define ROOM_DEPTH 0.58 /* in front of and behind a standing person */
#define SEAT_BACK 0.40
#define SEAT_FRONT 0.95
#define ROOM_EDGE 0.03 /* around the person in an unusual pose */

#define LABEL_MARGIN 6.0 /* to the edge of the picture  */
#define LABEL_GAP 4.0    /* between the labels          */
#define LABEL_FADE 24.0  /* sideways, see push_apart()  */

static double mixed(double a, double b, double part)
{
    return a + (b - a) * part;
}

/** Distance at which @p corner (relative to the target) is just in the picture. */
static double distance_for(const kg_side_camera_t *camera, kg_vec3_t corner)
{
    const double sideways = fabs(kg_vec3_dot(corner, camera->right)) / camera->tan_x;
    const double upwards = fabs(kg_vec3_dot(corner, camera->up)) / camera->tan_y;

    return fmax(sideways, upwards) - kg_vec3_dot(corner, camera->ahead);
}

static double distance_for_box(const kg_side_camera_t *camera, kg_vec3_t target, kg_vec3_t low,
                               kg_vec3_t high)
{
    double distance = 0.0;

    for (int i = 0; i < 8; i++) {
        const kg_vec3_t corner = kg_vec3((i & 1) ? high.x : low.x, (i & 2) ? high.y : low.y,
                                         (i & 4) ? high.z : low.z);

        distance = fmax(distance, distance_for(camera, kg_vec3_sub(corner, target)));
    }
    return distance;
}

void kg_side_camera_init(kg_side_camera_t *camera, const kg_rig_t *rig, const kg_rig_pose_t *pose,
                         kg_side_t near_side, double turn, double sitting, double zoom,
                         double width, double height)
{
    const double pitch = KG_CAMERA_PITCH_DEG * KG_RAD_PER_DEG;
    const double round = 0.5 * KG_PI * kg_clamp(turn, 0.0, 1.0);
    /* The way from the person to the camera, seen from above. */
    const double from_x = (near_side == KG_LEFT ? 1.0 : -1.0) * cos(round);
    const double from_z = sin(round);
    const double seated = kg_clamp(sitting, 0.0, 1.0);
    const double magnify = kg_clamp(zoom, 1.0, KG_CAMERA_MAX_ZOOM);
    const kg_vec3_t knees = kg_vec3_scale(
        kg_vec3_add(pose->joint[KG_JOINT_SHANK_L], pose->joint[KG_JOINT_SHANK_R]), 0.5);
    kg_vec3_t low = kg_vec3(pose->low.x, -ROOM_BELOW, mixed(-ROOM_DEPTH, -SEAT_BACK, seated));
    kg_vec3_t high = kg_vec3(pose->high.x, rig->height + ROOM_ABOVE,
                             mixed(ROOM_DEPTH, SEAT_FRONT, seated));
    const kg_vec3_t middle = kg_vec3(0.0, 0.5 * (low.y + high.y), 0.5 * (low.z + high.z));
    kg_vec3_t target;
    double distance;

    memset(camera, 0, sizeof(*camera));
    camera->width = fmax(width, 1.0);
    camera->height = fmax(height, 1.0);
    camera->ahead = kg_vec3(-from_x * cos(pitch), -sin(pitch), -from_z * cos(pitch));
    camera->right = kg_vec3(from_z, 0.0, -from_x);
    camera->up = kg_vec3(-from_x * sin(pitch), cos(pitch), -from_z * sin(pitch));
    camera->tan_y = tan(0.5 * KG_CAMERA_VIEW_DEG * KG_RAD_PER_DEG);
    camera->tan_x = camera->tan_y * camera->width / camera->height;

    low.x -= ROOM_EDGE;
    high.x += ROOM_EDGE;
    low.z = fmin(low.z, pose->low.z - ROOM_EDGE);
    high.z = fmax(high.z, pose->high.z + ROOM_EDGE);
    high.y = fmax(high.y, pose->high.y + ROOM_EDGE);
    distance = distance_for_box(camera, middle, low, high);

    /* Zooming narrows the view instead of moving the camera, and looks at the knees. */
    target = kg_vec3(0.0, mixed(knees.y, middle.y, 1.0 / magnify),
                     mixed(knees.z, middle.z, 1.0 / magnify));
    camera->tan_x /= magnify;
    camera->tan_y /= magnify;
    camera->eye = kg_vec3_sub(target, kg_vec3_scale(camera->ahead, distance));
}

void kg_side_camera_matrix(const kg_side_camera_t *camera, float matrix[16])
{
    const kg_vec3_t *axis[3] = { &camera->right, &camera->up, &camera->ahead };
    const double depth = (FAR_PLANE + NEAR_PLANE) / (FAR_PLANE - NEAR_PLANE);
    const double scale[3] = { 1.0 / camera->tan_x, 1.0 / camera->tan_y, depth };
    double shift[3];

    for (int row = 0; row < 3; row++) {
        shift[row] = -scale[row] * kg_vec3_dot(*axis[row], camera->eye);
        matrix[row] = (float)(scale[row] * axis[row]->x);
        matrix[4 + row] = (float)(scale[row] * axis[row]->y);
        matrix[8 + row] = (float)(scale[row] * axis[row]->z);
    }
    shift[2] -= 2.0 * FAR_PLANE * NEAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    for (int row = 0; row < 3; row++) {
        matrix[12 + row] = (float)shift[row];
    }
    matrix[3] = (float)camera->ahead.x;
    matrix[7] = (float)camera->ahead.y;
    matrix[11] = (float)camera->ahead.z;
    matrix[15] = (float)-kg_vec3_dot(camera->ahead, camera->eye);
}

kg_picture_point_t kg_side_camera_project(const kg_side_camera_t *camera, kg_vec3_t point)
{
    const kg_vec3_t offset = kg_vec3_sub(point, camera->eye);
    const double depth = fmax(kg_vec3_dot(offset, camera->ahead), NEAR_PLANE);
    kg_picture_point_t out;

    out.scale = 0.5 * camera->height / (camera->tan_y * depth);
    out.x = 0.5 * camera->width + out.scale * kg_vec3_dot(offset, camera->right);
    out.y = 0.5 * camera->height - out.scale * kg_vec3_dot(offset, camera->up);
    return out;
}

/* ----------------------------------------------------------------- labels */

/** @p top and @p bottom at least @p space apart, both inside the picture. */
static void push_apart(double *top, double *bottom, double space, double lowest)
{
    const double push = 0.5 * fmax(0.0, space - (*bottom - *top));

    *top = kg_clamp(*top - push, LABEL_MARGIN, fmax(LABEL_MARGIN, lowest));
    *bottom = kg_clamp(*bottom + push, LABEL_MARGIN, fmax(LABEL_MARGIN, lowest));
    if (*bottom - *top < space) { /* at an edge: only one of them can move */
        *bottom = fmin(fmax(*bottom, *top + space), fmax(LABEL_MARGIN, lowest));
        *top = fmin(*top, *bottom - space);
    }
}

bool kg_place_labels(const kg_label_request_t *request, kg_side_t *upper, kg_label_box_t box[2])
{
    const double w = request->label_width;
    const double h = request->label_height;
    const double lowest = request->height - LABEL_MARGIN - h;
    double y[2];
    double beside;
    double closeness;
    bool exchanged = false;
    int top;

    for (int side = 0; side < 2; side++) {
        double x = request->knee_x[side] + request->towards[side] * request->distance;

        if (request->towards[side] < 0.0) {
            x -= w;
        }
        x = kg_clamp(x, LABEL_MARGIN, fmax(LABEL_MARGIN, request->width - LABEL_MARGIN - w));
        y[side] = request->knee_y[side] - 0.5 * h;
        box[side] = (kg_label_box_t){ x, y[side], w, h };
    }
    top = *upper == KG_RIGHT ? KG_RIGHT : KG_LEFT;
    if (request->shown[0] && request->shown[1]) {
        /* Free space between the labels sideways; negative = one is above the other. The push
         * grows from 0 to full while they come closer, so it does not start with a jump. */
        beside = fabs(box[0].x - box[1].x) - w;
        closeness = kg_clamp(1.0 - (beside - LABEL_GAP) / LABEL_FADE, 0.0, 1.0);
        if (y[top] - y[1 - top] > 0.75 * h) {
            top = 1 - top;
            exchanged = closeness > 0.0;
        }
        push_apart(&y[top], &y[1 - top], closeness * (h + LABEL_GAP) - (1.0 - closeness) * 2.0 * h,
                   lowest);
    }
    *upper = (kg_side_t)top;
    for (int side = 0; side < 2; side++) {
        box[side].y = kg_clamp(y[side], LABEL_MARGIN, fmax(LABEL_MARGIN, lowest));
    }
    return exchanged;
}
