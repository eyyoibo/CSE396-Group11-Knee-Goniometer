/**
 * @file movement.h
 * @brief Movements to copy: build a template from a recording, score somebody who
 * does the same movement, and the text file a template is kept in.
 *
 * A template is the average repetition of the recording with a tolerance around it.
 * The points come from the knee angles. The camera's pose of the rest of the body
 * only answers one question: is it the same movement? A seated leg extension can
 * have the knee angles of a squat. If it is another movement, the whole score goes
 * down; if the camera could not check it, the score has an upper limit.
 *
 * Nothing here allocates memory. The working structures are big (see their
 * comments); do not put them on a small stack.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_MOVEMENT_H
#define KG_MOVEMENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/body.h"
#include "kg/side_pose.h"
#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------- what is measured */

typedef enum {
    KG_KNEE_ENCODER, /**< Measured by the device                       */
    KG_KNEE_CAMERA   /**< Measured by the camera: wider tolerances     */
} kg_knee_source_t;

/** One moment of a person; about 15 to 100 a second, in any rhythm. */
typedef struct {
    double t;                        /**< Seconds, any origin, must not run backwards */
    double knee_deg[2];              /**< Indexed by kg_side_t, NaN = unknown         */
    kg_knee_source_t knee_source[2];
    kg_side_angles_t pose;           /**< Whole figure, for the picture and for advice */
    bool pose_from_camera;           /**< Only true while the camera follows the body;
                                          false: made from the knees, or held         */
    bool leg_seen[2];                /**< The camera sees this leg itself; false: it is
                                          copied from the other one                   */
} kg_movement_sample_t;

/* ------------------------------------------------------------------- the template */

#define KG_MOVEMENT_POINTS 101              /**< 0 .. 100 % of a repetition        */
#define KG_MOVEMENT_ID_CAPACITY 37          /**< UUID text with its NUL            */
#define KG_MOVEMENT_NAME_CAPACITY 121       /**< Bytes of UTF-8 with the NUL       */
#define KG_MOVEMENT_DESCRIPTION_CAPACITY 2001
#define KG_MOVEMENT_MAX_REPETITIONS 100
#define KG_MOVEMENT_MIN_TOLERANCE_DEG 5.0
#define KG_MOVEMENT_MAX_TOLERANCE_DEG 45.0
#define KG_MOVEMENT_MAX_HOLD_S 600.0

typedef enum {
    KG_MOVEMENT_AUTO = -1, /**< Only as an option of kg_movement_build()   */
    KG_MOVEMENT_CYCLIC,    /**< Away from the start and back, e.g. a squat */
    KG_MOVEMENT_HOLD,      /**< Keep a pose, e.g. a wall sit               */
    KG_MOVEMENT_SINGLE     /**< Once from start to end, e.g. stand up      */
} kg_movement_kind_t;

typedef enum {
    KG_LEGS_AUTO = -1, /**< Only as an option of kg_movement_build() */
    KG_LEGS_BOTH,
    KG_LEGS_LEFT,
    KG_LEGS_RIGHT
} kg_movement_legs_t;

/** A movement to copy, about 14 KB. */
typedef struct {
    char id[KG_MOVEMENT_ID_CAPACITY];
    uint32_t version;       /**< 1, 2, ... counts the changes                       */
    char name[KG_MOVEMENT_NAME_CAPACITY];
    char description[KG_MOVEMENT_DESCRIPTION_CAPACITY]; /**< How it should be done  */
    int64_t created_s;      /**< Seconds since 1970, UTC                            */
    kg_movement_kind_t kind;
    kg_movement_legs_t legs;
    kg_knee_source_t knee_source;
    bool pose_from_camera;  /**< False: nobody can be checked against this pose     */
    bool leg_seen[2];       /**< The camera saw this leg; both false without camera */
    int target_repetitions;
    int recorded_repetitions; /**< Averaged; 0 = not recorded, made by the program  */
    double duration_s;      /**< One repetition; HOLD: like target_hold_s           */
    double target_hold_s;   /**< HOLD only, otherwise 0                             */
    double rest_deg[2];     /**< Knee while standing still before the movement; NaN =
                                 not measured, or a HOLD recorded in the pose       */
    /** The average repetition; [0] is the start pose, the last one the end pose.
     *  .knee of a measured leg is what was measured. */
    kg_side_angles_t pose[KG_MOVEMENT_POINTS];
    double tolerance_deg[2][KG_MOVEMENT_POINTS]; /**< max(5 deg, 1.5 SD)            */
} kg_movement_t;

/** @brief True if the knee of this side counts for the score. */
bool kg_movement_measures(const kg_movement_t *movement, kg_side_t side);

typedef struct {
    double low;  /**< Straightest */
    double high; /**< Depth       */
    double rom;  /**< high - low  */
} kg_movement_range_t;

kg_movement_range_t kg_movement_range(const kg_movement_t *movement, kg_side_t side);

/** @brief The figure at 0 .. 1 of a repetition, interpolated. */
kg_side_angles_t kg_movement_pose_at(const kg_movement_t *movement, double fraction);

/**
 * @brief Sets name and description, without spaces around them.
 * @return KG_ERR_SIZE if the name is empty or a text is too long, KG_ERR_FORMAT for
 *         text that is not UTF-8 or has control characters (line breaks are allowed
 *         in the description only). Then nothing is changed.
 */
kg_status_t kg_movement_set_text(kg_movement_t *movement, const char *name,
                                 const char *description);

/** @brief KG_OK if every field is inside its limits, as in a file. */
kg_status_t kg_movement_check(const kg_movement_t *movement);

/** @brief A squat that was calculated, not recorded; its name says so. */
void kg_movement_example(kg_movement_t *out);

/* ----------------------------------------------------- template from a recording */

#define KG_MOVEMENT_GRID_HZ 50
#define KG_MOVEMENT_MAX_RECORD_S 180
#define KG_MOVEMENT_GRID (KG_MOVEMENT_MAX_RECORD_S * KG_MOVEMENT_GRID_HZ + 1)

typedef struct {
    const char *id;          /**< UUID text, made by the caller            */
    const char *name;
    const char *description; /**< NULL = empty                             */
    int64_t created_s;
    kg_movement_kind_t kind; /**< KG_MOVEMENT_AUTO: see what it is         */
    kg_movement_legs_t legs; /**< KG_LEGS_AUTO: the legs that were measured
                                  and moved                                */
    int target_repetitions;  /**< 0 = as many as were recorded             */
    double target_hold_s;    /**< 0 = as long as was recorded              */
} kg_movement_options_t;

typedef enum {
    KG_BUILD_OK,
    KG_BUILD_ARGUMENT,      /**< NULL, or an option outside its limits (also texts) */
    KG_BUILD_NO_ANGLES,     /**< No knee was measured most of the time              */
    KG_BUILD_KNEE_MISSING,  /**< A leg that was asked for was not measured          */
    KG_BUILD_TOO_SHORT,     /**< Less than a second, or repetitions below 0.6 s     */
    KG_BUILD_TOO_LONG,      /**< More than KG_MOVEMENT_MAX_RECORD_S, or 20 s for one */
    KG_BUILD_NOTHING_MOVED, /**< Less than 15 degrees                               */
    KG_BUILD_NOT_CLOSED,    /**< Did not come back to the start, or never settled   */
    KG_BUILD_NOT_HELD,      /**< HOLD was asked for, but no pose was kept           */
    KG_BUILD_GAPS           /**< Every repetition has a hole in the measurement     */
} kg_build_result_t;

typedef struct {
    int found;           /**< Repetitions in the recording                      */
    int left_out;        /**< ... not used: holes, much smaller, other tempo    */
    bool zero_doubtful;  /**< The straight knee did not read about 0 degrees    */
    kg_side_t missing;   /**< KG_BUILD_KNEE_MISSING: which one                  */
} kg_build_report_t;

/** Work space of kg_movement_build(), about 220 KB; the content does not matter. */
typedef struct {
    double knee[2][KG_MOVEMENT_GRID];
    double master[KG_MOVEMENT_GRID];
} kg_movement_work_t;

/**
 * @brief Makes a template from a recording that starts at the start pose.
 *
 * Standing still at the start and the end is cut off. The repetitions are aligned
 * in time before they are averaged, so their peaks stay sharp.
 *
 * @param report May be NULL. @param out Only changed on KG_BUILD_OK.
 */
kg_build_result_t kg_movement_build(kg_movement_work_t *work, const kg_movement_sample_t *samples,
                                    size_t count, const kg_movement_options_t *options,
                                    kg_movement_t *out, kg_build_report_t *report);

/* ------------------------------------------------------------------------ score */

/** Highest score of a repetition the camera could not check. */
#define KG_MOVEMENT_UNCHECKED_LIMIT 60.0

/** Is it the same movement? */
typedef enum {
    KG_MATCH_NOT_CHECKED, /**< Template or person without a camera pose, or too little
                               of the body was seen: only the knees were compared */
    KG_MATCH_SAME,
    KG_MATCH_OTHER        /**< The body moves differently                          */
} kg_match_t;

/** The four parts of a score. */
typedef enum {
    KG_PART_SHAPE,    /**< 40: course of the angle (HOLD: how still)               */
    KG_PART_DEPTH,    /**< 30: angle reached                                       */
    KG_PART_TEMPO,    /**< 15: duration (HOLD: time inside the tolerance)          */
    KG_PART_SYMMETRY, /**< 15: left against right; left out if one knee is missing */
    KG_PART_COUNT
} kg_score_part_t;

typedef enum {
    KG_ADVICE_GOOD,
    KG_ADVICE_BEND_DEEPER,   /**< value = degrees                                  */
    KG_ADVICE_BEND_LESS,     /**< degrees                                          */
    KG_ADVICE_STRAIGHTEN,    /**< Come back / stretch further: degrees             */
    KG_ADVICE_SLOWER,        /**< Seconds that a repetition should take longer     */
    KG_ADVICE_FASTER,        /**< Seconds                                          */
    KG_ADVICE_LEFT_MORE,     /**< Bend the left knee more: degrees                 */
    KG_ADVICE_RIGHT_MORE,    /**< degrees                                          */
    KG_ADVICE_FOLLOW_FIGURE, /**< The course of the movement differs: mean degrees */
    KG_ADVICE_KEEP_STILL,    /**< HOLD: degrees of movement                        */
    KG_ADVICE_HOLD_LONGER,   /**< Seconds that are missing                         */
    KG_ADVICE_OTHER_MOVEMENT, /**< Hips or trunk do something else: degrees        */
    KG_ADVICE_TRUNK_UPRIGHT, /**< Leans too far forward: degrees                   */
    KG_ADVICE_TRUNK_FORWARD, /**< degrees                                          */
    KG_ADVICE_HIP_DEEPER,    /**< The thighs should move further: degrees          */
    KG_ADVICE_GO_TO_START,   /**< While waiting: take the start pose; degrees off  */
    KG_ADVICE_STAND_STILL,   /**< While waiting: keep still for a moment           */
    KG_ADVICE_NO_DATA,       /**< The knees that count are not measured            */
    KG_ADVICE_COUNT
} kg_advice_kind_t;

typedef struct {
    kg_advice_kind_t kind;
    double value;
} kg_advice_t;

/**
 * How far the body was from the template, as the directions of trunk, thighs and
 * shanks against the vertical. The template is scaled to the depth of the person, the
 * person is corrected by the pose at the start (a tilted camera) and by the delay of
 * the camera, and swapped legs are recognised. The numbers are the 80 % percentile of
 * the difference over the repetition.
 */
typedef struct {
    kg_match_t result;
    double factor;       /**< 0 .. 1 on the whole score; 1 if not checked          */
    double seen;         /**< Share of the time in which the camera saw the body   */
    double trunk_deg;    /**< NaN = not compared                                   */
    double thigh_deg[2];
    double shank_deg[2];
    double delay_s;      /**< Of the body behind the knees, that fitted best       */
} kg_match_report_t;

/** One finished repetition. The parts add up to @c score. */
typedef struct {
    double score;                   /**< 0 .. 100                                 */
    double points[KG_PART_COUNT];
    double possible[KG_PART_COUNT]; /**< Highest points, sum 100; 0 = left out    */
    double completion;              /**< HOLD: kept / target time, already in score */
    double duration_s;              /**< Compared part of the repetition          */
    double hold_s;                  /**< HOLD: time inside the tolerance          */
    double reached_deg[2];          /**< Depth (SINGLE: end), NaN = left out      */
    kg_match_report_t match;        /**< Already in score                         */
    kg_advice_t advice;             /**< The most important one                   */
} kg_repetition_t;

typedef struct {
    double score; /**< Mean of the repetitions * done / target                    */
    double points[KG_PART_COUNT]; /**< Add up to score                            */
    double possible[KG_PART_COUNT];
    int repetitions;
    int target;
    kg_match_t match;   /**< Of most of the repetitions                           */
    kg_advice_t advice; /**< What cost the most points over all repetitions       */
} kg_total_t;

typedef enum {
    KG_SCORER_WAITING, /**< For the start pose                 */
    KG_SCORER_READY,   /**< Between two repetitions            */
    KG_SCORER_MOVING,  /**< Inside a repetition, or in the pose */
    KG_SCORER_DONE     /**< The target is reached              */
} kg_scorer_phase_t;

/** What a window shows between the scores. */
typedef struct {
    kg_scorer_phase_t phase;
    double progress;     /**< 0 .. 1 inside the current repetition                */
    double elapsed_s;    /**< Time on the axis of the template (0 = its start), to
                              draw the person over it; NaN while not moving       */
    double hold_s;       /**< HOLD: time inside the tolerance                     */
    double knee_deg[2];  /**< Corrected zero, NaN = unknown                       */
    double zero_deg[2];  /**< What was taken off                                  */
    bool zero_doubtful;  /**< The device's zero seems not to be set: angles are
                              counted from the standing angle at the start        */
    kg_advice_t advice;  /**< Waiting, or right after a dropped repetition        */
} kg_scorer_live_t;

/** Bits returned by kg_scorer_push(). */
enum {
    KG_EVENT_READY = 1,    /**< The start pose was found                       */
    KG_EVENT_STARTED = 2,  /**< A repetition began                             */
    KG_EVENT_FINISHED = 4, /**< scorer->last holds its score                   */
    KG_EVENT_DROPPED = 8,  /**< Not counted: hole, shorter than 0.6 s or longer
                                than 20 s                                      */
    KG_EVENT_DONE = 16     /**< The target is reached                          */
};

#define KG_SCORER_RING (22 * KG_MOVEMENT_GRID_HZ)

#define KG_SCORER_BODY 5

/** Private: one step of the regular time grid. */
typedef struct {
    double knee[2];
    float body[KG_SCORER_BODY]; /**< Trunk, thighs, shanks                   */
    uint8_t camera_knee;        /**< Bit per side                            */
    uint8_t body_seen;          /**< The sample of this step had a camera pose */
} kg_scorer_step_t;

/** Private: sums over a kept pose. */
typedef struct {
    long steps;
    long inside;
    long count[2];
    double mean[2];
    double squares[2];
    double body[KG_SCORER_BODY];
    long body_count[KG_SCORER_BODY];
    long body_seen;
    long camera;
} kg_scorer_hold_t;

/** Caller-owned state, about 65 KB. Read @c live, @c last; the rest is private. */
typedef struct {
    kg_scorer_live_t live;
    kg_repetition_t last;
    int repetitions; /**< Finished so far */

    kg_movement_t movement;
    double curve[KG_MOVEMENT_POINTS]; /**< Mean knee, degrees away from the rest */
    double range;        /**< Of the curve                                   */
    double direction;    /**< +1: the movement bends the knees                   */
    bool start_straight; /**< The start pose is the straight one                 */
    double base[2];      /**< The person's knees at the start                    */
    double body_base[KG_SCORER_BODY]; /**< The person's body at the start, NaN = unknown */

    kg_scorer_step_t ring[KG_SCORER_RING];
    long steps;          /**< Steps written so far                               */
    double origin;       /**< Time of step 0                                     */
    double last_t;
    double known_t[2];   /**< Last sample with this knee                         */
    double known_deg[2];
    double body_t[KG_SCORER_BODY];
    float body_deg[KG_SCORER_BODY];
    long waiting_since;

    bool armed;          /**< Was back at the start since the last repetition    */
    double smooth;
    long unknown;        /**< Steps in a row without a knee                      */
    long begin;          /**< Step from which the current repetition may begin   */
    long entered;
    double peak;
    long peak_at;
    double valley;
    long valley_at;
    long reached_at;     /**< SINGLE: when it came near the end pose, -1 = not yet */
    kg_scorer_hold_t hold;
    long outside;        /**< HOLD: steps in a row away from the pose        */

    double sum_points[KG_PART_COUNT];
    double sum_possible[KG_PART_COUNT];
    int matches[3];                      /**< Repetitions per kg_match_t     */
    double advice_loss[KG_ADVICE_COUNT]; /**< Points lost for each reason    */
    double advice_value[KG_ADVICE_COUNT];
    int advice_count[KG_ADVICE_COUNT];
} kg_scorer_t;

/** @brief Starts a new try; copies the movement. KG_ERR_* if it is not usable. */
kg_status_t kg_scorer_init(kg_scorer_t *scorer, const kg_movement_t *movement);

/** @brief One sample; returns KG_EVENT_* bits. Samples out of order are ignored. */
unsigned kg_scorer_push(kg_scorer_t *scorer, const kg_movement_sample_t *sample);

/** @brief The person stops: a pose that is still kept counts, half a repetition not. */
unsigned kg_scorer_finish(kg_scorer_t *scorer);

/** @brief The result so far. */
kg_total_t kg_scorer_total(const kg_scorer_t *scorer);

/* ------------------------------------------------------------------------- file */

#define KG_MOVEMENT_FILE_EXTENSION ".kgmove"
#define KG_MOVEMENT_FILE_CAPACITY 24576 /**< No file is longer */

/**
 * @brief Writes the text of a .kgmove file: UTF-8, "\n", '.' as the decimal point.
 * @param length Bytes without the NUL that is added.
 * @return KG_OK, KG_ERR_SIZE if @p capacity is too small, or what
 *         kg_movement_check() says.
 */
kg_status_t kg_movement_write(const kg_movement_t *movement, char *out, size_t capacity,
                              size_t *length);

/**
 * @brief Reads the text of a .kgmove file from anybody.
 * @return KG_OK, or KG_ERR_SIZE, KG_ERR_FORMAT, KG_ERR_RANGE; then @p out is unchanged.
 */
kg_status_t kg_movement_read(const char *text, size_t length, kg_movement_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_MOVEMENT_H */
