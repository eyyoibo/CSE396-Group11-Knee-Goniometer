/**
 * @file figure2d.h
 * @brief Geometry of the 2D figure.
 *
 * The 2D figure is the camera's whole-body pose redrawn on a clean stage. Only
 * the knees are measured: when the encoders stream, each shank is redrawn from
 * the knee at the encoder angle. Without a camera, or when nobody is seen, the
 * figure is a synthetic person who squats with the encoder knees.
 *
 * Screen coordinates: x right, y down, in pixels of the view. Angles that end
 * in _deg are degrees.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FIGURE2D_H
#define KG_FIGURE2D_H

#include <stdbool.h>

#include "kg/body.h"
#include "kg/side_pose.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double x;
    double y;
} kg_vec2_t;

typedef struct {
    double width;
    double height;
} kg_size2_t;

/** view = point * scale + offset */
typedef struct {
    double scale;
    double offset_x;
    double offset_y;
} kg_fit_t;

/** The part of the view in which the angle tags may lie. */
typedef struct {
    double width;
    double height;
    double top;    /**< Below the caption          */
    double bottom; /**< Above the read-out strip   */
} kg_box_t;

#define KG_FIGURE2D_GROUND 0.8 /**< Height of the ground line as a share of the view */
#define KG_FIGURE2D_FILL 0.5   /**< Shoulder to ankle as a share of the view height  */
#define KG_FIGURE2D_MAX_KNEE_DEG 150.0
#define KG_FIGURE2D_MAX_DRAG_DEG 140.0 /**< A dragged knee cannot be bent further */

/* ----------------------------------------------------------- small pieces */

kg_vec2_t kg_vec2(double x, double y);
kg_vec2_t kg_vec2_rotate(kg_vec2_t v, double rad);

/** @brief Image landmarks in pixels of a @p frame_width x @p frame_height picture. */
void kg_image_points(const kg_landmark_t image[KG_LANDMARK_COUNT], double frame_width,
                     double frame_height, kg_vec2_t out[KG_LANDMARK_COUNT]);

/**
 * @brief Scale and offset that put the body in the view.
 *
 * The body length (shoulder to ankle of the better-seen side) fills @p fill of
 * the view height, the lowest foot stands on the ground line and the hips are
 * centred. The body length does not change while squatting.
 */
kg_fit_t kg_fit_body(const kg_landmark_t image[KG_LANDMARK_COUNT], double frame_width,
                     double frame_height, double view_width, double view_height, double fill);

/** @brief Moves a fit towards @p next by @p factor (0..1); NULL = no fit yet. */
kg_fit_t kg_blend_fit(const kg_fit_t *previous, kg_fit_t next, double factor);

kg_vec2_t kg_apply_fit(kg_vec2_t point, kg_fit_t fit);

/**
 * @brief Which way the knee bends on the screen: +1 = the shank is the thigh
 * turned clockwise, -1 = counter-clockwise.
 *
 * From the shank when the knee is clearly bent, otherwise from the foot: the
 * shank swings to the side opposite the toes.
 */
int kg_bend_sign(kg_vec2_t hip, kg_vec2_t knee, kg_vec2_t ankle, kg_vec2_t heel, kg_vec2_t toe);

/** @brief Ankle when the shank leaves the knee at @p flexion_deg from the thigh. */
kg_vec2_t kg_shank_at(kg_vec2_t hip, kg_vec2_t knee, double flexion_deg, double shank_length,
                      int sign);

/** @brief Flexion (0 .. 150) that puts the shank through @p point. */
double kg_flexion_towards(kg_vec2_t hip, kg_vec2_t knee, kg_vec2_t point);

/**
 * @brief The same for a pointer that drags the shank: in front of the knee gives
 * 0 and high above it the maximum, so the angle does not jump (0 .. 140).
 */
double kg_flexion_dragged(kg_vec2_t hip, kg_vec2_t knee, kg_vec2_t point, int sign);

#define KG_PROTRACTOR_TICKS 19

/** Arc at the knee from the thigh's extension (0 degrees) to the shank. */
typedef struct {
    double radius;
    double start_deg; /**< Screen angle of the 0 mark: 0 = right, 90 = down      */
    double sweep_deg; /**< Signed, + clockwise; 0 = nothing to draw              */
    kg_vec2_t start;
    kg_vec2_t end;
    int tick_count;                         /**< One tick every 10 degrees       */
    kg_vec2_t tick[KG_PROTRACTOR_TICKS][2]; /**< Inner and outer end             */
    kg_vec2_t label_at;
} kg_protractor_t;

kg_protractor_t kg_protractor(kg_vec2_t hip, kg_vec2_t knee, double flexion_deg, double radius,
                              int sign);

/**
 * @brief Centre of a knee's angle tag: in front of the knee, @p distance away
 * from it, wholly inside the free area.
 */
kg_vec2_t kg_knee_tag_at(kg_vec2_t hip, kg_vec2_t knee, int sign, double distance, kg_size2_t tag,
                         kg_box_t box);

/** @brief Stacks two overlapping tags (@p a on top), kept in the free area. */
void kg_separate_tags(kg_vec2_t *a, kg_vec2_t *b, kg_size2_t tag, kg_box_t box);

/* ------------------------------------------------------ synthetic person */

/** Options of kg_synthetic_person(); start from kg_person_options(). */
typedef struct {
    double thigh_m; /**< 0 = default (0.45) */
    double shank_m; /**< 0 = default (0.43) */
    bool sitting;   /**< Thighs horizontal, the shanks follow the knees */
    /** The side towards the camera. KG_LEFT: the person looks to the left of the picture. */
    kg_side_t near_side;
    double far_visibility; /**< Visibility of the far leg (0.8), the near one has 0.98 */
} kg_person_options_t;

/** @brief Standing, left side near, default lengths. */
kg_person_options_t kg_person_options(void);

/**
 * @brief The landmarks a camera at the side would give for a person with the
 * given knee angles (0 .. 150, NaN = 0): a squat, or a seated person.
 *
 * @param image Orthographic side view, 1.9 m of the scene on 80 % of the height,
 *        the floor at y = 0.94; may be NULL.
 * @param world Metres from the middle of the hips, y down, z away from the camera;
 *        may be NULL.
 * @param aspect Frame width / height.
 */
void kg_synthetic_person(double left_knee_deg, double right_knee_deg,
                         const kg_person_options_t *options, double aspect,
                         kg_landmark_t image[KG_LANDMARK_COUNT],
                         kg_landmark_t world[KG_LANDMARK_COUNT]);

/**
 * @brief Turns a person about the vertical until they face the viewer.
 *
 * The hips and shoulders say where the person looks, so it does not matter from
 * which side the camera sees them. The left side of the person comes to the right,
 * as for somebody who stands opposite. From a camera at the side the widths come
 * from its depth, which is less exact than what lies in the picture.
 *
 * @param world Landmarks in metres, see kg_synthetic_person().
 * @param out x to the right and y down, metres from the middle of the hips.
 * @return False if the hips and shoulders do not show a direction.
 */
bool kg_front_points(const kg_landmark_t world[KG_LANDMARK_COUNT],
                     kg_vec2_t out[KG_LANDMARK_COUNT]);

/* ------------------------------------------------------- the moving figure */

/** One displayed frame of the 2D figure. */
typedef struct {
    double t; /**< Seconds, see kg_side_input_t */
    kg_camera_event_t camera;
    const kg_landmark_t *image; /**< Needed for KG_CAMERA_PERSON */
    /** Show the person from the front, whatever the camera sees; needs world. */
    bool from_front;
    const kg_landmark_t *world; /**< Landmarks in metres, only used for from_front */
    double aspect;
    double knee_deg[2];       /**< Encoder angles, NaN = none */
    bool knees_from_encoders; /**< Show knee_deg where it is a number */
    bool sitting;
    double thigh_m; /**< Proportions of the synthetic person, 0 = default */
    double shank_m;
} kg_figure2d_input_t;

/** Private: one leg below the hip. */
typedef struct {
    bool seen;
    double last_seen;             /**< Clock, NaN = never                        */
    double weight;                /**< 1 = own landmarks .. 0 = like the other leg */
    kg_vec2_t offset[4];          /**< Knee, ankle, heel, toe from the hip       */
    kg_vec2_t fallback[4];        /**< The same of what replaces a hidden leg    */
    int sign;                     /**< See kg_bend_sign()                        */
    double sign_since;            /**< Clock since the other sign is measured    */
} kg_figure2d_leg_t;

/**
 * Keeps the figure calm: the same HOLD and RETURN as kg_side_pose_t. The points
 * are in units of the body length, the ground at y = 0, the hips at x = 0.
 */
typedef struct {
    kg_presence_t presence;
    /* state */
    bool gate[KG_LANDMARK_COUNT];
    bool primed;
    int knee_source;    /**< See kg_side_pose_t */
    bool from_front;    /**< The view of the last update */
    kg_one_euro_t smooth[KG_LANDMARK_COUNT][2]; /**< Against the jitter of the landmarks */
    kg_fit_t fit;       /**< Picture to body units */
    double fit_clock;   /**< Clock of the last followed frame, NaN = no fit */
    kg_figure2d_leg_t leg[2];
    kg_vec2_t center;   /**< Torso and body length in the picture, for jumps */
    double size;
    kg_vec2_t candidate_center; /**< The same of somebody who is not trusted yet */
    double candidate_size;
    double candidate_since;
    double candidate_last;
    kg_vec2_t live[KG_LANDMARK_COUNT];
    kg_vec2_t from[KG_LANDMARK_COUNT];
    double live_opacity[KG_LANDMARK_COUNT];
    double from_opacity[KG_LANDMARK_COUNT];
    double front_seen;   /**< The same as front, of the picture     */
    kg_side_t near_seen; /**< The side of the person in the picture */
    kg_side_t near_shown; /**< The same while TRACKING              */
    kg_side_t near_side; /**< The side of the synthetic person      */
    /* result */
    kg_vec2_t point[KG_LANDMARK_COUNT];
    double opacity[KG_LANDMARK_COUNT]; /**< 0 = hidden .. 1 */
    /**
     * Side to which each knee bends, see kg_bend_sign(). It moves between -1 and
     * 1 within a quarter of a second, so a shank never jumps to the other side.
     * In the view from the front it says on which side of the knee its tag is.
     */
    double bend[2];
    /**
     * 0 = seen from the side .. 1 = facing the camera (or the back). A shank that
     * bends in the depth must not be drawn swinging out to the side.
     */
    double front;
    double seat; /**< 0 = standing .. 1 = the synthetic person sits on a stool */
} kg_figure2d_t;

void kg_figure2d_init(kg_figure2d_t *figure);

/** @brief Forgets the person; the next update starts from the synthetic one. */
void kg_figure2d_reset(kg_figure2d_t *figure);

/** @brief The side of the shown person that is towards the viewer: this leg is drawn on top. */
kg_side_t kg_figure2d_near(const kg_figure2d_t *figure);

/** @brief One displayed frame; the result is figure->point and figure->opacity. */
void kg_figure2d_update(kg_figure2d_t *figure, const kg_figure2d_input_t *input);

/* ------------------------------------------------------------- the drawing */

typedef struct {
    kg_vec2_t hip;
    kg_vec2_t knee;
    kg_vec2_t ankle;        /**< At the shown angle         */
    kg_vec2_t heel;
    kg_vec2_t toe;
    kg_vec2_t camera_ankle; /**< At the camera's knee angle */
    double angle_deg;       /**< The angle to write         */
    bool known;             /**< False: resting pose, nothing is measured */
    bool camera;            /**< Draw the camera's leg too  */
    int sign;               /**< See kg_bend_sign()         */
    kg_protractor_t arc;
    kg_vec2_t tag;          /**< Centre of the angle tag    */
} kg_leg_drawing_t;

/** Sizes in pixels, and the angles to draw. */
typedef struct {
    double width;
    double height;
    double caption;    /**< Height of the caption                              */
    kg_size2_t tag;
    double arc_radius;
    double tag_distance;
    double knee_deg[2];        /**< Encoder angles, NaN = as the figure stands */
    double camera_knee_deg[2]; /**< Angle of the dashed leg, NaN = none        */
} kg_figure2d_view_t;

typedef struct {
    kg_vec2_t point[KG_LANDMARK_COUNT];
    kg_leg_drawing_t leg[2]; /**< Indexed by kg_side_t */
    kg_vec2_t head;          /**< Middle of the head */
    double head_radius;
    double front; /**< See kg_figure2d_t: the arcs mean nothing at 1 */
    double ground_y;
    double scale; /**< Pixels per body length */
} kg_figure2d_drawing_t;

/**
 * @brief Everything the painter needs, in pixels of the view.
 *
 * Seen from the side the shank is drawn at exactly the encoder angle; the more the
 * person turns to the camera, the more it follows the picture. The angle to write
 * is always the measured one. The tags do not cover a knee if there is room.
 */
void kg_figure2d_layout(const kg_figure2d_t *figure, const kg_figure2d_view_t *view,
                        kg_figure2d_drawing_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_FIGURE2D_H */
