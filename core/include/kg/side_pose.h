/**
 * @file side_pose.h
 * @brief The pose of the figure seen from the side, from camera landmarks and
 * encoder angles.
 *
 * The figure is only looked at from the side, so a pose is a small set of
 * flexion angles in the person's own front-to-back plane. Knees and elbows can
 * only bend like hinges, and noise in the depth of a single camera cannot twist
 * a limb.
 *
 * The way of one angle: landmarks -> angle -> joint limits -> implausible
 * jumps are left out -> One Euro filter -> highest speed.
 *
 * Two levels decide what is shown while something is not seen:
 * - Limb: an arm or a leg that is hidden (normal for the far leg in a side
 *   view) keeps its pose for a moment and then follows the visible one.
 * - Body: without a usable person the whole figure is frozen (HOLD), then all
 *   joints go back to the resting pose together (RETURN), and stay there
 *   (REST). It follows the camera again after several good frames in a row and
 *   is blended in, so it never jumps.
 *
 * Without a camera the figure squats with the encoder knees: hips, trunk and
 * ankles follow them so that the body stays above the feet.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_SIDE_POSE_H
#define KG_SIDE_POSE_H

#include <stdbool.h>

#include "kg/body.h"
#include "kg/one_euro.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Joint angles in degrees; all zero = standing straight with hanging arms.
 * Arrays are indexed by kg_side_t.
 */
typedef struct {
    double trunk;       /**< Lean of the upper body from the vertical, + forwards */
    double head;        /**< Nod relative to the trunk, + forwards                */
    double hip[2];      /**< Thigh relative to the vertical, + knee forwards      */
    double knee[2];     /**< Flexion, + heel towards the buttocks                 */
    double ankle[2];    /**< + dorsiflexion / - plantarflexion                    */
    double shoulder[2]; /**< Upper arm relative to the vertical, + forwards       */
    double elbow[2];    /**< Flexion, + hand forwards                             */
    double wrist[2];    /**< Hand against the forearm, + towards the palm         */
} kg_side_angles_t;

typedef enum {
    KG_BODY_REST,     /**< Nobody is seen: resting pose                     */
    KG_BODY_TRACKING, /**< The body follows the camera                      */
    KG_BODY_HOLD,     /**< The person was just lost: frozen                 */
    KG_BODY_RETURN    /**< On the way back to the resting pose              */
} kg_body_state_t;

/** What the camera has to say in one update. */
typedef enum {
    KG_CAMERA_OFF,          /**< No camera is running                        */
    KG_CAMERA_NO_NEW_FRAME, /**< Running, nothing new since the last update  */
    KG_CAMERA_NO_PERSON,    /**< A new frame, nobody was found in it         */
    KG_CAMERA_PERSON        /**< A new frame with landmarks                  */
} kg_camera_event_t;

/* ---------------------------------------------------- is somebody there? */

/** What the caller made of a camera event; the input of kg_presence_update(). */
typedef enum {
    KG_FRAME_OFF,    /**< The camera is off                                   */
    KG_FRAME_NONE,   /**< No new frame                                        */
    KG_FRAME_BAD,    /**< Nobody, or too little of them to use                */
    KG_FRAME_GOOD,   /**< A usable person                                     */
    KG_FRAME_FROZEN /**< Usable, but not trusted yet (a jump): wait          */
} kg_frame_quality_t;

/**
 * The states of the whole body. The 2D and the 3D figure use the same rules:
 * REST -> TRACKING after regain_s of good frames without a gap,
 * TRACKING -> HOLD when nothing usable came for grace_s,
 * HOLD -> RETURN hold_s after the loss, RETURN -> REST after return_s,
 * HOLD, RETURN -> TRACKING like REST. Switching the camera off skips HOLD.
 */
typedef struct {
    /* settings, seconds */
    double grace_s;  /**< A gap this short is not a loss (0.12)               */
    double hold_s;   /**< Frozen this long, counted from the loss (0.6)       */
    double return_s; /**< Way back to the resting pose (0.8)                  */
    double regain_s; /**< Good frames in a row until the person counts (0.15)  */
    double blend_s;  /**< Blend into the live pose (0.4)                      */
    double stale_s;  /**< No new frame for this long is a loss (0.4)           */
    /* state */
    kg_body_state_t state;
    double clock;       /**< Seconds that went by; only grows, no long steps  */
    double last_t;      /**< Time of the last update, NaN = none              */
    double last_frame;  /**< Clock of the last camera frame                   */
    double lost_since;  /**< Clock, NaN = not lost                            */
    double good_since;  /**< Clock of the first of the good frames, NaN = none */
    double phase_start; /**< Clock at which the current blend began           */
} kg_presence_t;

void kg_presence_init(kg_presence_t *presence);
void kg_presence_reset(kg_presence_t *presence);

/** @brief Moves the clock to @p t; returns the step in seconds, 0 .. 0.25. */
double kg_presence_advance(kg_presence_t *presence, double t);

/** @brief One step of the states; true if the state changed. */
bool kg_presence_update(kg_presence_t *presence, kg_frame_quality_t frame);

/** @brief Starts the blend of TRACKING or RETURN again (REST becomes RETURN). */
void kg_presence_restart_blend(kg_presence_t *presence);

/** @brief Progress of the current blend, eased: 0 = old pose, 1 = new pose. */
double kg_presence_blend(const kg_presence_t *presence);

/* --------------------------------------------------------- the side pose */

/** One displayed frame. */
typedef struct {
    double t;                   /**< Seconds, any origin, must not run backwards */
    kg_camera_event_t camera;
    const kg_landmark_t *world; /**< KG_LANDMARK_COUNT, NULL = use the image      */
    const kg_landmark_t *image; /**< KG_LANDMARK_COUNT, NULL = use the world only */
    double aspect;              /**< Frame width / height                         */
    double knee_deg[2];         /**< Encoder angles, NaN = none                   */
    bool knees_from_encoders;   /**< Show knee_deg where it is a number           */
} kg_side_input_t;

typedef struct {
    kg_side_angles_t angles;
    kg_body_state_t state;
    bool seen[2];              /**< The leg follows its own landmarks             */
    double camera_knee_deg[2]; /**< The camera's own knee angle, NaN = not seen   */
    kg_side_t near_side;       /**< The leg nearer to the camera; the last known  */
} kg_side_output_t;

/** One Euro filter of an angle in degrees. */
typedef struct {
    double min_cutoff_hz;
    double beta; /**< Per degree/s */
} kg_side_smoothing_t;

/** Everything that can be tuned; kg_side_pose_init() sets the values in brackets. */
typedef struct {
    double visibility_on;     /**< A landmark is seen from here on (0.5)          */
    double visibility_off;    /**< ... until it falls below this (0.3)            */
    double edge_margin;       /**< Nearer to the edge of the picture = not seen (0.03) */
    double limb_hold_s;       /**< A hidden limb keeps its pose (0.5)             */
    double limb_blend_s;      /**< Blend to the other limb, or back (0.4)         */
    double jump_accept_s;     /**< A jump that lasts this long is believed (0.5)  */
    double jump_m;            /**< Jump of the torso between two frames, metres (0.25) */
    double jump_m_per_s;      /**< ... plus this for every second between them (2) */
    double jump_size;         /**< Change of the person's size, factor (1.35)     */
    double turn_deg;          /**< A turn by more than this in one frame is a jump (100) */
    double direction_tau_s;   /**< Smoothing of the direction the person looks (0.1) */
    double direction_min;     /**< Agreement of hips, shoulders and feet, 0..1 (0.35) */
    double near_on;           /**< near_side changes from this sine of the turn on (0.25) */
    double out_of_plane;      /**< Least part of a limb's length in the side view (0.35) */
    double outlier_deg;       /**< Jump of one angle that is left out (30) ...    */
    double outlier_s;         /**< ... for at most this long (0.2)                */
    /**
     * Smoothing of the angles. Seen from the side they lie in the picture, which is
     * precise, so the figure follows quickly; the more the person faces the camera,
     * the more they come from the noisy depth. The short parts (head, feet, arms)
     * and the hands, which are only 9 cm long, have their own values.
     */
    kg_side_smoothing_t smooth_side;        /**< (2, 0.08) */
    kg_side_smoothing_t smooth_side_short;  /**< (2, 0.06) */
    kg_side_smoothing_t smooth_side_hand;   /**< (1.5, 0.04) */
    kg_side_smoothing_t smooth_depth;       /**< (1.2, 0.018) */
    kg_side_smoothing_t smooth_depth_short; /**< (1.2, 0.008) */
    kg_side_smoothing_t smooth_depth_hand;  /**< (1, 0.006) */
    double d_cutoff_hz;       /**< Smoothing of the speed for all of them (1.5)   */
    double head_neutral_deg;  /**< Nose below the ears when looking ahead (10)    */
    kg_side_angles_t lowest;  /**< Joint limits                                   */
    kg_side_angles_t highest;
    kg_side_angles_t speed;   /**< Highest speeds, deg/s                          */
} kg_side_config_t;

/** The angles between the landmarks and the figure; legs as hip-ankle line, knee, foot. */
enum {
    KG_PARAM_TRUNK,
    KG_PARAM_HEAD,
    KG_PARAM_LINE,                          /**< Hip to ankle, + ankle forwards */
    KG_PARAM_KNEE = KG_PARAM_LINE + 2,      /**< The left one, the right follows */
    KG_PARAM_FOOT = KG_PARAM_KNEE + 2,      /**< Sole to the floor, + toes up   */
    KG_PARAM_SHOULDER = KG_PARAM_FOOT + 2,
    KG_PARAM_ELBOW = KG_PARAM_SHOULDER + 2,
    KG_PARAM_WRIST = KG_PARAM_ELBOW + 2,
    KG_PARAM_COUNT = KG_PARAM_WRIST + 2
};

enum {
    KG_LIMB_TRUNK,
    KG_LIMB_HEAD,
    KG_LIMB_LEG,
    KG_LIMB_FOOT = KG_LIMB_LEG + 2,
    KG_LIMB_ARM = KG_LIMB_FOOT + 2,
    KG_LIMB_HAND = KG_LIMB_ARM + 2,
    KG_LIMB_COUNT = KG_LIMB_HAND + 2
};

typedef enum {
    KG_LIMB_OWN,   /**< Follows its own landmarks */
    KG_LIMB_HELD,  /**< Just hidden: frozen       */
    KG_LIMB_OTHER, /**< Copies the other side     */
    KG_LIMB_REST   /**< Resting pose              */
} kg_limb_source_t;

/** Private: what is known about one limb. */
typedef struct {
    kg_limb_source_t source;
    double last_seen;   /**< Clock of the last frame with it, NaN = never      */
    double seen_since;  /**< Clock of the first frame of the current run       */
    double blend_start;
} kg_side_limb_t;

/** Private: one filtered angle. */
typedef struct {
    kg_one_euro_t filter;
    double last;          /**< Clock of the last accepted sample               */
    double outlier_since; /**< NaN = the last sample was accepted              */
} kg_side_channel_t;

/** Private: where a person was last seen and which way they looked. */
typedef struct {
    bool known;
    double forward_x; /**< Unit vector, x right in the picture, z to the camera */
    double forward_z;
    double center_x;  /**< Torso in the picture, frame heights; NaN = unknown  */
    double center_y;
    double size;      /**< Frame heights per metre, NaN = unknown              */
    double since;     /**< Clock of the first frame                            */
    double last;      /**< Clock of the last frame                             */
} kg_side_person_t;

/** Caller-owned state; only the settings may be changed from outside, after init. */
typedef struct {
    kg_side_config_t config;
    kg_presence_t presence;
    /* state */
    bool sitting;
    bool primed;       /**< False until the first update                       */
    int knee_source;   /**< Bit per leg: the encoder drives it; bit 2: sitting */
    bool gate[KG_LANDMARK_COUNT];
    kg_side_person_t person;    /**< The person the figure follows             */
    kg_side_person_t candidate; /**< Somebody new, not trusted yet             */
    kg_side_channel_t channel[KG_PARAM_COUNT];
    kg_side_limb_t limb[KG_LIMB_COUNT];
    double limb_from[KG_PARAM_COUNT]; /**< Start of the blend of each limb     */
    double live[KG_PARAM_COUNT];      /**< Pose of the camera                  */
    double from[KG_PARAM_COUNT];      /**< Start of the blend of the body      */
    kg_side_t near_side;
    kg_side_output_t out;             /**< What was shown last                 */
} kg_side_pose_t;

/** @brief Default settings, standing, nobody seen. */
void kg_side_pose_init(kg_side_pose_t *pose);

/** @brief Forgets the person and shows the resting pose at once; the settings stay. */
void kg_side_pose_reset(kg_side_pose_t *pose);

/** @brief Resting pose: seated (hips and knees at 90 degrees) or standing. */
void kg_side_pose_set_sitting(kg_side_pose_t *pose, bool sitting);

/** @brief One displayed frame; returns the same as pose->out. */
kg_side_output_t kg_side_pose_update(kg_side_pose_t *pose, const kg_side_input_t *input);

/** @brief A side input without a camera and without encoder angles. */
kg_side_input_t kg_side_input(double t);

/**
 * @brief The pose without a camera: a squat with the given knees, the body above
 * the feet; sitting: the thighs stay horizontal and only the shanks move.
 * @param knee_deg NaN = unknown: like the other knee (sitting: 90 degrees); both
 *        NaN = the resting pose.
 */
kg_side_angles_t kg_side_pose_from_knees(const double knee_deg[2], bool sitting);

#ifdef __cplusplus
}
#endif

#endif /* KG_SIDE_POSE_H */
