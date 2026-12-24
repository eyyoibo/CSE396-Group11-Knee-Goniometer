/**
 * @file body_motion.h
 * @brief Camera landmarks to a stable skeleton for the 3D character.
 *
 * - One frame: the metric world landmarks give every joint, so lengths do not
 *   depend on where the person stands. They are turned into the scene frame:
 *   x to the person's left, y up, z towards the camera, in metres.
 * - Visibility hysteresis: a joint is "seen" from 0.5 on and until it falls
 *   below 0.3, so a flickering landmark does not make a limb jump.
 * - Smoothing: one One Euro filter per coordinate, driven by the frame time.
 * - Hold, then rest: a joint that is hidden or outside the picture keeps its
 *   position for a second and then eases to the standing rest pose.
 * - Root and ground: the figure follows the person sideways (with a 3 cm dead
 *   band, so a standing person's feet stay planted) and its lowest foot stands
 *   on the floor.
 * - Encoder knees: optionally the knee angles come from the encoders and the
 *   camera only gives the direction of the legs.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_BODY_MOTION_H
#define KG_BODY_MOTION_H

#include <stdbool.h>

#include "kg/body.h"
#include "kg/one_euro.h"
#include "kg/vec3.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KG_VISIBILITY_ON 0.5
#define KG_VISIBILITY_OFF 0.3
#define KG_MOTION_HOLD_S 1.0
#define KG_MAX_KNEE_DEG 160.0 /**< The knee is a hinge, 0 to 160 degrees */

/** @brief Schmitt trigger on a visibility; returns the new "seen". */
bool kg_visibility_gate(bool seen, double visibility, double on, double off);

/** @brief World landmark (y down, z away from the camera) to the scene frame. */
kg_vec3_t kg_to_scene(kg_vec3_t world);

/** @brief Moves towards @p target with the time constant @p tau_s. */
kg_vec3_t kg_ease_towards(kg_vec3_t current, kg_vec3_t target, double dt, double tau_s);

/** @brief The KG_LANDMARK_COUNT joints of the standing rest pose, scene frame. */
const kg_vec3_t *kg_rest_pose(void);

/** @brief Knee flexion of a leg: 0 = straight. */
double kg_knee_flexion_deg(kg_vec3_t hip, kg_vec3_t knee, kg_vec3_t ankle);

/**
 * @brief Bends one leg to exactly @p deg (limited to 0 .. 160).
 *
 * Hip and knee stay; the shank turns about the knee's hinge axis and keeps its
 * length, heel and foot follow the ankle as one piece.
 *
 * @param points KG_LANDMARK_COUNT joints in the scene frame.
 */
void kg_set_knee_flexion(kg_vec3_t *points, kg_side_t side, double deg);

/* ------------------------------------------------------------- the tracker */

typedef enum {
    KG_MOTION_TRACKING = 0, /**< Both legs are seen          */
    KG_MOTION_HOLDING = 1,  /**< A joint of a leg is hidden  */
    KG_MOTION_RESTING = 2   /**< Nobody is seen              */
} kg_motion_state_t;

/** The skeleton of one frame: metres, the lowest foot at y = 0. */
typedef struct {
    kg_vec3_t point[KG_LANDMARK_COUNT];
    kg_vec3_t root; /**< Pelvis: x sideways in the picture, y above the floor */
    kg_motion_state_t state;
    bool seen[KG_LANDMARK_COUNT];
} kg_body_frame_t;

/** One joint between frames. */
typedef struct {
    kg_vec3_t point;
    bool gate; /**< Visible enough (hysteresis) */
    bool lost; /**< Not seen since lost_since   */
    double lost_since;
    kg_one_euro_t filter[3];
} kg_motion_joint_t;

typedef struct {
    bool knees_from_encoders; /**< May be changed at any time */
    /* state */
    kg_motion_joint_t joint[KG_LANDMARK_COUNT];
    bool primed; /**< False until the first frame */
    double t;
    double root_x;
    bool ground_ready;
    double ground;
} kg_body_motion_t;

void kg_body_motion_init(kg_body_motion_t *motion, bool knees_from_encoders);

/** @brief Forgets everything: the next frame starts from the rest pose. */
void kg_body_motion_reset(kg_body_motion_t *motion);

/**
 * @brief Feeds one camera frame.
 *
 * @param t Frame time in seconds; any origin, must grow.
 * @param image KG_LANDMARK_COUNT image landmarks, NULL = nobody was found.
 * @param world The world landmarks of the same frame, NULL = not available: the
 *        image landmarks are used, scaled to a 1.7 m person.
 * @param aspect Frame width / height.
 * @param left_knee_deg, right_knee_deg Encoder angles, NaN = unknown.
 */
void kg_body_motion_update(kg_body_motion_t *motion, double t, const kg_landmark_t *image,
                           const kg_landmark_t *world, double aspect, double left_knee_deg,
                           double right_knee_deg, kg_body_frame_t *out);

/* ---------------------------------------- landmarks without a camera */

/**
 * @brief World landmarks of a person who faces the camera with bent knees.
 * @param sitting Thighs horizontal: at 90 degrees the shanks hang down.
 */
void kg_synthetic_world_landmarks(double left_knee_deg, double right_knee_deg, bool sitting,
                                  kg_landmark_t out[KG_LANDMARK_COUNT]);

/**
 * @brief Image landmarks for world landmarks, with the person in mid-frame.
 * @param frame_heights_per_metre Size of the person in the picture (0.45).
 */
void kg_image_landmarks_from_world(const kg_landmark_t world[KG_LANDMARK_COUNT], double aspect,
                                   double frame_heights_per_metre,
                                   kg_landmark_t out[KG_LANDMARK_COUNT]);

#ifdef __cplusplus
}
#endif

#endif /* KG_BODY_MOTION_H */
