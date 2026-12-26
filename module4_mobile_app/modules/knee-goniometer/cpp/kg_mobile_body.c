/**
 * @file kg_mobile_body.c
 * @brief The 2D and the 3D figure, as the phone app calls them (see kg_mobile.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_mobile.h"

#include <string.h>

_Static_assert(sizeof(kg_side_angles_t) == KG_MOBILE_ANGLES * sizeof(double),
               "the angles are an array of doubles");

/** The landmarks of one frame; the pointers of an input lead here. */
typedef struct {
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
} landmarks_t;

static void read_landmarks(const double *input, landmarks_t *out)
{
    const double *image = input + KG_MOBILE_BODY_IMAGE;
    const double *world = input + KG_MOBILE_BODY_WORLD;

    for (int i = 0; i < KG_LANDMARK_COUNT; i++, image += 4, world += 3) {
        out->image[i] = (kg_landmark_t){ image[0], image[1], image[2], image[3] };
        /* MediaPipe gives both lists the same visibility. */
        out->world[i] = (kg_landmark_t){ world[0], world[1], world[2], image[3] };
    }
}

void kg_mobile_body_init(kg_mobile_body_t *body)
{
    memset(body, 0, sizeof(*body));
    kg_side_pose_init(&body->side);
    kg_figure2d_init(&body->figure);
}

void kg_mobile_body_reset(kg_mobile_body_t *body)
{
    kg_side_pose_reset(&body->side);
    kg_figure2d_reset(&body->figure);
}

void kg_mobile_body_sitting(kg_mobile_body_t *body, int sitting)
{
    kg_side_pose_set_sitting(&body->side, sitting != 0);
}

void kg_mobile_body_update(kg_mobile_body_t *body, double now_ms, const double *input,
                           double *out)
{
    kg_side_input_t frame = kg_side_input(kg_clock_seconds(&body->clock, now_ms));
    kg_side_output_t pose;
    landmarks_t landmarks;

    frame.camera = (kg_camera_event_t)input[KG_MOBILE_BODY_CAMERA];
    frame.aspect = input[KG_MOBILE_BODY_ASPECT];
    frame.knee_deg[KG_LEFT] = input[KG_MOBILE_BODY_LEFT_KNEE];
    frame.knee_deg[KG_RIGHT] = input[KG_MOBILE_BODY_RIGHT_KNEE];
    frame.knees_from_encoders = input[KG_MOBILE_BODY_FROM_ENCODERS] != 0.0;
    if (frame.camera == KG_CAMERA_PERSON) {
        read_landmarks(input, &landmarks);
        frame.image = landmarks.image;
        frame.world = input[KG_MOBILE_BODY_HAS_WORLD] != 0.0 ? landmarks.world : NULL;
    }
    pose = kg_side_pose_update(&body->side, &frame);
    memcpy(out + KG_MOBILE_POSE_ANGLES, &pose.angles, sizeof(pose.angles));
    out[KG_MOBILE_POSE_STATE] = pose.state;
    out[KG_MOBILE_POSE_LEFT_SEEN] = pose.seen[KG_LEFT] ? 1.0 : 0.0;
    out[KG_MOBILE_POSE_RIGHT_SEEN] = pose.seen[KG_RIGHT] ? 1.0 : 0.0;
    out[KG_MOBILE_POSE_LEFT_CAMERA_KNEE] = pose.camera_knee_deg[KG_LEFT];
    out[KG_MOBILE_POSE_RIGHT_CAMERA_KNEE] = pose.camera_knee_deg[KG_RIGHT];
    out[KG_MOBILE_POSE_NEAR_SIDE] = pose.near_side;
}

void kg_mobile_figure_update(kg_mobile_body_t *body, double now_ms, const double *input)
{
    landmarks_t landmarks;
    kg_figure2d_input_t frame = {
        .t = kg_clock_seconds(&body->clock, now_ms),
        .camera = (kg_camera_event_t)input[KG_MOBILE_BODY_CAMERA],
        .aspect = input[KG_MOBILE_BODY_ASPECT],
        .knee_deg = { input[KG_MOBILE_BODY_LEFT_KNEE], input[KG_MOBILE_BODY_RIGHT_KNEE] },
        .knees_from_encoders = input[KG_MOBILE_BODY_FROM_ENCODERS] != 0.0,
        .sitting = body->side.sitting,
        .from_front = input[KG_MOBILE_BODY_FROM_FRONT] != 0.0,
    };

    if (frame.camera == KG_CAMERA_PERSON) {
        read_landmarks(input, &landmarks);
        frame.image = landmarks.image;
        frame.world = input[KG_MOBILE_BODY_HAS_WORLD] != 0.0 ? landmarks.world : NULL;
    }
    kg_figure2d_update(&body->figure, &frame);
}

static void write_point(double *out, kg_vec2_t point)
{
    out[0] = point.x;
    out[1] = point.y;
}

static void write_leg(const kg_leg_drawing_t *leg, double *out)
{
    double *tick = out + KG_MOBILE_DRAW_TICK;

    memset(out, 0, KG_MOBILE_DRAW_VALUES * sizeof(*out));
    write_point(out + KG_MOBILE_DRAW_HIP, leg->hip);
    write_point(out + KG_MOBILE_DRAW_KNEE, leg->knee);
    write_point(out + KG_MOBILE_DRAW_ANKLE, leg->ankle);
    write_point(out + KG_MOBILE_DRAW_HEEL, leg->heel);
    write_point(out + KG_MOBILE_DRAW_TOE, leg->toe);
    write_point(out + KG_MOBILE_DRAW_CAMERA_ANKLE, leg->camera_ankle);
    write_point(out + KG_MOBILE_DRAW_TAG, leg->tag);
    write_point(out + KG_MOBILE_DRAW_ARC_START, leg->arc.start);
    write_point(out + KG_MOBILE_DRAW_ARC_END, leg->arc.end);
    out[KG_MOBILE_DRAW_ARC_RADIUS] = leg->arc.radius;
    out[KG_MOBILE_DRAW_ARC_SWEEP] = leg->arc.sweep_deg;
    out[KG_MOBILE_DRAW_ANGLE] = leg->angle_deg;
    out[KG_MOBILE_DRAW_KNOWN] = leg->known ? 1.0 : 0.0;
    out[KG_MOBILE_DRAW_CAMERA] = leg->camera ? 1.0 : 0.0;
    out[KG_MOBILE_DRAW_SIGN] = leg->sign;
    out[KG_MOBILE_DRAW_TICKS] = leg->arc.tick_count;
    for (int i = 0; i < leg->arc.tick_count; i++, tick += 4) {
        write_point(tick, leg->arc.tick[i][0]);
        write_point(tick + 2, leg->arc.tick[i][1]);
    }
}

void kg_mobile_figure_layout(const kg_mobile_body_t *body, const double *view, double *out)
{
    const kg_figure2d_view_t wanted = {
        .width = view[KG_MOBILE_VIEW_WIDTH],
        .height = view[KG_MOBILE_VIEW_HEIGHT],
        .caption = view[KG_MOBILE_VIEW_CAPTION],
        .tag = { view[KG_MOBILE_VIEW_TAG_WIDTH], view[KG_MOBILE_VIEW_TAG_HEIGHT] },
        .arc_radius = view[KG_MOBILE_VIEW_ARC_RADIUS],
        .tag_distance = view[KG_MOBILE_VIEW_TAG_DISTANCE],
        .knee_deg = { view[KG_MOBILE_VIEW_LEFT_KNEE], view[KG_MOBILE_VIEW_RIGHT_KNEE] },
        .camera_knee_deg = { view[KG_MOBILE_VIEW_LEFT_CAMERA_KNEE],
                             view[KG_MOBILE_VIEW_RIGHT_CAMERA_KNEE] },
    };
    const kg_figure2d_t *figure = &body->figure;
    double *point = out + KG_MOBILE_LAYOUT_POINTS;
    kg_figure2d_drawing_t drawing;

    kg_figure2d_layout(figure, &wanted, &drawing);
    write_point(out + KG_MOBILE_LAYOUT_HEAD_X, drawing.head);
    out[KG_MOBILE_LAYOUT_HEAD_RADIUS] = drawing.head_radius;
    out[KG_MOBILE_LAYOUT_FRONT] = drawing.front;
    out[KG_MOBILE_LAYOUT_SEAT] = figure->seat;
    out[KG_MOBILE_LAYOUT_NEAR_SIDE] = kg_figure2d_near(figure);
    out[KG_MOBILE_LAYOUT_GROUND_Y] = drawing.ground_y;
    out[KG_MOBILE_LAYOUT_SCALE] = drawing.scale;
    for (int i = 0; i < KG_LANDMARK_COUNT; i++, point += 3) {
        write_point(point, drawing.point[i]);
        point[2] = figure->opacity[i];
    }
    write_leg(&drawing.leg[KG_LEFT], out + KG_MOBILE_LAYOUT_LEGS);
    write_leg(&drawing.leg[KG_RIGHT], out + KG_MOBILE_LAYOUT_LEGS + KG_MOBILE_DRAW_VALUES);
}

double kg_mobile_flexion_dragged(double hip_x, double hip_y, double knee_x, double knee_y,
                                 double x, double y, int sign)
{
    return kg_flexion_dragged(kg_vec2(hip_x, hip_y), kg_vec2(knee_x, knee_y), kg_vec2(x, y),
                              sign);
}

void kg_mobile_person(double left_deg, double right_deg, int near_side, int sitting,
                      double aspect, double *out)
{
    kg_person_options_t options = kg_person_options();
    double *world = out + 4 * KG_LANDMARK_COUNT;
    landmarks_t landmarks;

    options.near_side = near_side == KG_RIGHT ? KG_RIGHT : KG_LEFT;
    options.sitting = sitting != 0;
    kg_synthetic_person(left_deg, right_deg, &options, aspect, landmarks.image, landmarks.world);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++, out += 4, world += 3) {
        out[0] = landmarks.image[i].x;
        out[1] = landmarks.image[i].y;
        out[2] = landmarks.image[i].z;
        out[3] = landmarks.image[i].visibility;
        world[0] = landmarks.world[i].x;
        world[1] = landmarks.world[i].y;
        world[2] = landmarks.world[i].z;
    }
}
