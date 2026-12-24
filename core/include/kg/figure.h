/**
 * @file figure.h
 * @brief Geometry of the stick figure: legs, poses, the orbit camera and
 * dragging a leg on the screen.
 *
 * World axes (one unit is roughly a thigh length): x points forward, the way
 * the figure faces; y points down, like a screen y; z points to the default
 * viewer, so the left leg is the near one. The knee bends in the x-y plane.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FIGURE_H
#define KG_FIGURE_H

#include <stdbool.h>

#include "kg/body.h"
#include "kg/vec3.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Body proportions; the legs are about half of the body height. */
#define KG_FIGURE_THIGH 0.78
#define KG_FIGURE_SHANK 0.76
#define KG_FIGURE_FOOT 0.30
#define KG_FIGURE_TORSO 1.0 /**< Hip joint to shoulder line */
#define KG_FIGURE_UPPER_ARM 0.46
#define KG_FIGURE_FOREARM 0.38
#define KG_FIGURE_HEAD_RADIUS 0.22
#define KG_FIGURE_HEAD_RISE 0.32 /**< Head centre above the shoulders */
#define KG_FIGURE_HIP_HALF_WIDTH 0.12
#define KG_FIGURE_SHOULDER_HALF_WIDTH 0.22

#define KG_MAX_DRAG_KNEE_DEG 140.0

/* --------------------------------------------------- one leg, side view */

typedef struct {
    double x;
    double y;
} kg_point_t;

typedef struct {
    kg_point_t hip;
    kg_point_t knee;
    kg_point_t ankle;
    kg_point_t toe;
} kg_leg_points_t;

/** Segment lengths, in any unit. */
typedef struct {
    double thigh;
    double shank;
    double foot;
} kg_leg_lengths_t;

/**
 * @brief Joint positions of one leg, x forward and y down.
 * @param knee_deg Knee flexion; NaN draws a straight leg.
 * @param ankle_deg + dorsiflexion / - plantarflexion; NaN = neutral.
 * @param sitting Thigh horizontal instead of vertical.
 */
kg_leg_points_t kg_leg_points(kg_point_t hip, kg_leg_lengths_t lengths, double knee_deg,
                              double ankle_deg, bool sitting);

/** @brief Shortest distance from @p p to the segment @p a - @p b. */
double kg_distance_to_segment(kg_point_t p, kg_point_t a, kg_point_t b);

/* ------------------------------------------------------------------ poses */

/**
 * Where every body segment points, as unit vectors. The figure is built from
 * these with fixed lengths, so a noisy source cannot stretch the body.
 * Arrays are indexed by kg_side_t.
 */
typedef struct {
    kg_vec3_t up;           /**< Hips to shoulders       */
    kg_vec3_t lateral;      /**< Right side to left side */
    kg_vec3_t nose;         /**< Head centre to nose     */
    kg_vec3_t thigh[2];     /**< Hip to knee             */
    kg_vec3_t shank[2];     /**< Knee to ankle           */
    kg_vec3_t foot[2];      /**< Ankle to toe            */
    kg_vec3_t upper_arm[2]; /**< Shoulder to elbow       */
    kg_vec3_t forearm[2];   /**< Elbow to hand           */
} kg_pose_t;

/** Joint positions of a pose, the middle of the hips at the origin. */
typedef struct {
    kg_vec3_t top; /**< Middle of the shoulders */
    kg_vec3_t head;
    kg_vec3_t nose;
    kg_vec3_t shoulder[2];
    kg_vec3_t elbow[2];
    kg_vec3_t hand[2];
    kg_vec3_t hip[2];
    kg_vec3_t knee[2];
    kg_vec3_t ankle[2];
    kg_vec3_t toe[2];
} kg_joints_t;

/** @brief The upright figure with the given angles, indexed by kg_side_t. */
kg_pose_t kg_encoder_pose(const double knee_deg[2], const double ankle_deg[2], bool sitting);

/** @brief The upright figure with straight legs. */
kg_pose_t kg_standing_pose(void);

kg_joints_t kg_pose_joints(const kg_pose_t *pose);

/** @brief Angle between the thigh and the shank of a pose. */
double kg_pose_knee_flexion_deg(const kg_pose_t *pose, kg_side_t side);

/** @brief How far down the pose must move so its lowest foot is on the floor. */
double kg_pose_ground_offset(const kg_pose_t *pose);

/* ----------------------------------------------------------- orbit camera */

/** Looks at @c pivot; pixels = scale * zoom * perspective * body units. */
typedef struct {
    double yaw_deg;
    double pitch_deg;
    double zoom;
    double scale;      /**< Pixels per body unit        */
    kg_point_t center; /**< Screen position of the pivot */
    kg_vec3_t pivot;
} kg_orbit_camera_t;

typedef struct {
    kg_point_t screen;
    double depth; /**< Behind the pivot, in body units      */
    double scale; /**< Perspective: 1 at the pivot, < 1 farther away */
} kg_projected_t;

/** @brief Default yaw, pitch and zoom (a three-quarter view); the rest stays. */
void kg_orbit_camera_reset_view(kg_orbit_camera_t *camera);

/** @brief Mouse drag: right turns the figure right, down looks from higher up. */
void kg_orbit_camera_drag(kg_orbit_camera_t *camera, double dx_px, double dy_px,
                          double deg_per_px);

void kg_orbit_camera_zoom(kg_orbit_camera_t *camera, double factor);

/** @brief World vector to camera axes: yaw about the vertical axis, then pitch. */
kg_vec3_t kg_orbit_camera_rotate(const kg_orbit_camera_t *camera, kg_vec3_t v);

kg_projected_t kg_orbit_camera_project(const kg_orbit_camera_t *camera, kg_vec3_t point);

/**
 * @brief Knee flexion whose projected ankle is closest to @p target.
 *
 * The leg stays in its side-view plane at depth @p z, so the result is always
 * a legal angle (0 .. KG_MAX_DRAG_KNEE_DEG), from every viewing angle.
 */
double kg_knee_angle_from_screen(const kg_orbit_camera_t *camera, double z, kg_point_t target,
                                 bool sitting);

#ifdef __cplusplus
}
#endif

#endif /* KG_FIGURE_H */
