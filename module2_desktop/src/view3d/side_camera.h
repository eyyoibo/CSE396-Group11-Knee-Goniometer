/**
 * @file side_camera.h
 * @brief The fixed side camera of the 3D figure and the places of the knee labels.
 *
 * The camera looks along the x axis from far away, a few degrees downwards, so the
 * person is seen in profile. Its distance only depends on the shape of the picture:
 * it moves back a little, without a jump, when a pose needs more room than a
 * standing or squatting person (arms overhead).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_SIDE_CAMERA_H
#define KG_SIDE_CAMERA_H

#include <stdbool.h>

#include "kg/body.h"
#include "view3d/figure_rig.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KG_CAMERA_VIEW_DEG 25.0 /**< Field of view from top to bottom */
#define KG_CAMERA_PITCH_DEG 3.0 /**< Downwards                        */
#define KG_CAMERA_MAX_ZOOM 3.0

typedef struct {
    kg_vec3_t eye;
    kg_vec3_t right; /**< Directions of the picture in the world */
    kg_vec3_t up;
    kg_vec3_t ahead;
    double tan_x; /**< Half the picture at distance 1 */
    double tan_y;
    double width; /**< Of the picture, in the unit of the labels */
    double height;
} kg_side_camera_t;

/**
 * @brief Looks at the person from the side, from the front, or from between.
 *
 * @param near_side  The leg nearer to the camera; the right one makes the person look
 *                   to the right.
 * @param turn       0 = from this side, 1 = from the front: the camera goes round the person.
 * @param sitting    0 to 1, as for kg_rig_pose().
 * @param zoom       1 = whole person, up to KG_CAMERA_MAX_ZOOM = the knees.
 */
void kg_side_camera_init(kg_side_camera_t *camera, const kg_rig_t *rig, const kg_rig_pose_t *pose,
                         kg_side_t near_side, double turn, double sitting, double zoom,
                         double width, double height);

/** Column-major matrix for the graphics card: world to clip space. */
void kg_side_camera_matrix(const kg_side_camera_t *camera, float matrix[16]);

typedef struct {
    double x;
    double y;
    double scale; /**< Size of one metre there */
} kg_picture_point_t;

/** Where a point of the world is in the picture; y points down. */
kg_picture_point_t kg_side_camera_project(const kg_side_camera_t *camera, kg_vec3_t point);

typedef struct {
    double x; /**< Left */
    double y; /**< Top  */
    double width;
    double height;
} kg_label_box_t;

typedef struct {
    double knee_x[2]; /**< The knees in the picture, indexed by kg_side_t           */
    double knee_y[2];
    bool shown[2];
    double towards[2]; /**< +1 = the label is to the right of its knee, -1 = to the left */
    double distance; /**< From the knee to the label                                */
    double label_width;
    double label_height;
    double width; /**< Of the picture */
    double height;
} kg_label_request_t;

/**
 * @brief Places both labels beside their knees, inside the picture, without overlap.
 *
 * @param upper  The label that goes above the other one when they are close. It is only
 *               exchanged when the knees have clearly passed each other, so labels do not
 *               flicker; start with the far leg and keep the value between calls.
 * @return True if @p upper was exchanged: the labels have changed places.
 */
bool kg_place_labels(const kg_label_request_t *request, kg_side_t *upper, kg_label_box_t box[2]);

#ifdef __cplusplus
}
#endif

#endif /* KG_SIDE_CAMERA_H */
