/**
 * @file retarget.h
 * @brief Image landmarks of a camera frame to a pose of the stick figure.
 *
 * Only directions are taken from the camera (see kg_pose_t). A segment whose
 * landmarks are not visible keeps its last direction. A leg is followed only
 * while its hip, knee and ankle are all seen and inside the frame.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_RETARGET_H
#define KG_RETARGET_H

#include <stdbool.h>

#include "kg/body.h"
#include "kg/figure.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KG_LEG_HOLD_S 1.0 /**< A leg outside the frame keeps its direction this long */

/** @brief True if the hip, knee or ankle lies outside the camera frame. */
bool kg_leg_out_of_frame(const kg_landmark_t landmarks[KG_LANDMARK_COUNT], kg_side_t side);

/** @brief True if the leg is inside the frame and its joints are visible. */
bool kg_leg_is_seen(const kg_landmark_t landmarks[KG_LANDMARK_COUNT], kg_side_t side);

/**
 * @brief Pose of one frame.
 * @param aspect Frame width / height.
 * @param previous Used for every segment that is not visible; NULL = standing.
 * @param depth_gain Scales the landmarks' depth; below 1 it calms the noisy
 *        depth estimate of a single camera.
 */
kg_pose_t kg_pose_from_landmarks(const kg_landmark_t landmarks[KG_LANDMARK_COUNT], double aspect,
                                 const kg_pose_t *previous, double depth_gain);

/** @brief Directions moved @p weight (0 to 1) of the way from @p a to @p b. */
kg_pose_t kg_blend_poses(const kg_pose_t *a, const kg_pose_t *b, double weight);

/**
 * Smooths the poses of successive frames. A leg that is out of the frame is
 * held for KG_LEG_HOLD_S and then eases back to standing straight; a leg that
 * is only hidden stays where it was.
 */
typedef struct {
    double smoothing; /**< Weight of the newest frame, 1 = no smoothing (0.5) */
    double depth_gain; /**< See kg_pose_from_landmarks() (0.5)                 */
    /* state */
    bool primed; /**< False until the first frame */
    kg_pose_t pose;
    double last_time;
    bool lost[2]; /**< Out of the frame since lost_since */
    double lost_since[2];
} kg_pose_tracker_t;

void kg_pose_tracker_init(kg_pose_tracker_t *tracker, double smoothing, double depth_gain);
void kg_pose_tracker_reset(kg_pose_tracker_t *tracker);

/** @brief Feeds one frame taken at @p now (seconds); the result is tracker->pose. */
void kg_pose_tracker_update(kg_pose_tracker_t *tracker,
                            const kg_landmark_t landmarks[KG_LANDMARK_COUNT], double aspect,
                            double now);

/**
 * @brief The landmarks a camera would report for @p pose, person in mid-frame.
 * @param facing 1, or -1 to mirror the person so that they look to the left.
 */
void kg_synthetic_landmarks(const kg_pose_t *pose, double aspect, double facing,
                            kg_landmark_t out[KG_LANDMARK_COUNT]);

#ifdef __cplusplus
}
#endif

#endif /* KG_RETARGET_H */
