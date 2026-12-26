/**
 * @file figure3d.c
 * @brief The 3D person for the web page: file, pose, camera and labels.
 *
 * The page draws exactly what the desktop program draws: this file only hands
 * the C code of module2_desktop/src/view3d to JavaScript. Compiled to WebAssembly
 * by scripts/build-figure.js. One page shows one character, so its state is kept
 * here; the numbers go through two buffers whose order is given by the enums, which
 * web/figure3d/character.ts repeats.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "view3d/side_camera.h"

#define EXPORT(name) __attribute__((export_name(#name))) name

enum {
    IN_ANGLES,                   /* kg_side_angles_t */
    IN_SITTING = IN_ANGLES + 14, /* 0 to 1 */
    IN_NEAR_SIDE,
    IN_TURN, /* 0 from the side to 1 from the front */
    IN_ZOOM,
    IN_WIDTH,
    IN_HEIGHT,
    IN_CAMERA_SIDE, /* -1 = no leg of the camera */
    IN_CAMERA_KNEE,
    IN_VALUES,
    /* for the labels */
    LABEL_KNEE_X = 0,
    LABEL_KNEE_Y = 2,
    LABEL_SHOWN = 4,
    LABEL_TOWARDS = 6,
    LABEL_DISTANCE = 8,
    LABEL_WIDTH,
    LABEL_HEIGHT,
    LABEL_PICTURE_WIDTH,
    LABEL_PICTURE_HEIGHT,
    LABEL_UPPER
};

enum {
    OUT_VIEW,                                          /* column-major matrix          */
    OUT_EYE = OUT_VIEW + 16,
    OUT_SKIN = OUT_EYE + 3,                            /* see kg_rig_skin()            */
    OUT_CAMERA_SKIN = OUT_SKIN + 4 * KG_JOINT_COUNT,   /* of the camera's leg          */
    OUT_JOINTS = OUT_CAMERA_SKIN + 4 * KG_JOINT_COUNT, /* world                        */
    OUT_FOOT_TURN = OUT_JOINTS + 3 * KG_JOINT_COUNT,   /* left, right                  */
    OUT_STOOL = OUT_FOOT_TURN + 2,
    OUT_GLOW,                                          /* x, y, metre in the picture   */
    OUT_FLOOR_METRE = OUT_GLOW + 3,
    OUT_HIP,                                           /* left x, y, right x, y        */
    OUT_KNEE = OUT_HIP + 4,
    OUT_ANKLE = OUT_KNEE + 4,
    OUT_METRE = OUT_ANKLE + 4,                         /* at the near knee             */
    OUT_TENSION,                                       /* muscle, then left, right     */
    OUT_VALUES = OUT_TENSION + 2 * KG_MUSCLE_COUNT
};

static kg_character_model_t model;
static kg_rig_t rig;
static char error[200];
static double in[IN_VALUES];
static float out[OUT_VALUES];

_Static_assert(sizeof(kg_side_angles_t) == 14 * sizeof(double), "14 angles");

uint8_t *EXPORT(figure_allocate)(int size)
{
    return malloc((size_t)size);
}

/** Reads the character file in @p data and frees it; 0 = refused, see figure_error(). */
int EXPORT(figure_load)(uint8_t *data, int size)
{
    const bool fine = kg_character_model_parse(&model, data, (size_t)size, error, sizeof(error));

    free(data);
    if (fine) {
        kg_rig_init(&rig, &model);
    }
    return fine;
}

const char *EXPORT(figure_error)(void) { return error; }
double *EXPORT(figure_input)(void) { return in; }
float *EXPORT(figure_output)(void) { return out; }
int EXPORT(figure_vertex_count)(void) { return model.vertex_count; }
int EXPORT(figure_index_count)(void) { return model.index_count; }
const kg_model_vertex_t *EXPORT(figure_vertices)(void) { return model.vertex; }
const uint32_t *EXPORT(figure_indices)(void) { return model.index; }

/** sRGB colour (channel 0 to 2) or roughness (3) of a material; negative = no such material. */
double EXPORT(figure_material)(int material, int channel)
{
    if (material < 0 || material >= model.material_count) {
        return -1.0;
    }
    return channel < 3 ? model.material[material].color[channel]
                       : model.material[material].roughness;
}

/** Height of the foot joint in the bind pose. */
double EXPORT(figure_ankle_height)(int side) { return rig.bind[KG_JOINT_FOOT_L + side].y; }

double EXPORT(figure_stool_radius)(void) { return KG_STOOL_RADIUS; }

/** Numbers of the shaders; the order is that of WORDS in web/figure3d/scene.ts. */
double EXPORT(figure_shader_number)(int number)
{
    const double numbers[] = {
        KG_JOINT_COUNT, 2 * KG_MUSCLE_COUNT, KG_JOINT_UPPER_ARM_L, KG_SHAPE_GIRDLE,
        KG_MODEL_SWELL, KG_GIRDLE_IN, KG_CAP_IN, KG_CAP_LOW, KG_CAP_HIGH,
    };

    return number >= 0 && number < (int)(sizeof(numbers) / sizeof(*numbers)) ? numbers[number]
                                                                              : (double)NAN;
}

int EXPORT(figure_muscle_count)(void) { return KG_MUSCLE_COUNT; }

static void put_point(float *to, const kg_side_camera_t *camera, kg_vec3_t point)
{
    const kg_picture_point_t p = kg_side_camera_project(camera, point);

    to[0] = (float)p.x;
    to[1] = (float)p.y;
}

/** Poses the person and the camera for one picture. */
void EXPORT(figure_pose)(void)
{
    const kg_side_t near_side = in[IN_NEAR_SIDE] == KG_LEFT ? KG_LEFT : KG_RIGHT;
    const double sitting = in[IN_SITTING];
    kg_side_angles_t angles;
    kg_rig_pose_t pose;
    kg_side_camera_t camera;
    float skin[KG_JOINT_COUNT][4];

    memcpy(&angles, in, sizeof(angles));
    kg_rig_pose(&rig, &angles, sitting, &pose);
    kg_side_camera_init(&camera, &rig, &pose, near_side, in[IN_TURN], sitting, in[IN_ZOOM],
                        in[IN_WIDTH], in[IN_HEIGHT]);

    kg_side_camera_matrix(&camera, out + OUT_VIEW);
    out[OUT_EYE] = (float)camera.eye.x;
    out[OUT_EYE + 1] = (float)camera.eye.y;
    out[OUT_EYE + 2] = (float)camera.eye.z;
    kg_rig_skin(&rig, &pose, skin);
    memcpy(out + OUT_SKIN, skin, sizeof(skin));
    memcpy(out + OUT_TENSION, pose.tension, sizeof(pose.tension));
    for (int j = 0; j < KG_JOINT_COUNT; j++) {
        out[OUT_JOINTS + 3 * j] = (float)pose.joint[j].x;
        out[OUT_JOINTS + 3 * j + 1] = (float)pose.joint[j].y;
        out[OUT_JOINTS + 3 * j + 2] = (float)pose.joint[j].z;
    }
    out[OUT_STOOL] = (float)pose.stool_height;

    const kg_vec3_t middle = {0.0, 0.95, pose.joint[KG_JOINT_PELVIS].z};
    put_point(out + OUT_GLOW, &camera, middle);
    out[OUT_GLOW + 2] = (float)kg_side_camera_project(&camera, middle).scale;
    const kg_vec3_t floor = {0.0, 0.0, 0.05 + 0.2 * sitting};
    out[OUT_FLOOR_METRE] = (float)kg_side_camera_project(&camera, floor).scale;
    for (int side = 0; side < 2; side++) {
        out[OUT_FOOT_TURN + side] = (float)pose.turn[KG_JOINT_FOOT_L + side];
        put_point(out + OUT_HIP + 2 * side, &camera, pose.joint[KG_JOINT_THIGH_L + side]);
        put_point(out + OUT_KNEE + 2 * side, &camera, pose.joint[KG_JOINT_SHANK_L + side]);
        put_point(out + OUT_ANKLE + 2 * side, &camera, pose.joint[KG_JOINT_FOOT_L + side]);
    }
    out[OUT_METRE] =
        (float)kg_side_camera_project(&camera, pose.joint[KG_JOINT_SHANK_L + near_side]).scale;

    if (in[IN_CAMERA_SIDE] >= 0.0) {
        kg_rig_bend_knee(&rig, &pose, in[IN_CAMERA_SIDE] == KG_LEFT ? KG_LEFT : KG_RIGHT,
                         in[IN_CAMERA_KNEE]);
        kg_rig_skin(&rig, &pose, skin);
        memcpy(out + OUT_CAMERA_SKIN, skin, sizeof(skin));
    }
}

/**
 * Places the labels: x and y of the left and the right one in the output.
 * Returns the side of the upper label.
 */
int EXPORT(figure_labels)(void)
{
    kg_label_request_t request;
    kg_label_box_t box[2];
    kg_side_t upper = in[LABEL_UPPER] == KG_LEFT ? KG_LEFT : KG_RIGHT;

    for (int side = 0; side < 2; side++) {
        request.knee_x[side] = in[LABEL_KNEE_X + side];
        request.knee_y[side] = in[LABEL_KNEE_Y + side];
        request.shown[side] = in[LABEL_SHOWN + side] != 0.0;
        request.towards[side] = in[LABEL_TOWARDS + side];
    }
    request.distance = in[LABEL_DISTANCE];
    request.label_width = in[LABEL_WIDTH];
    request.label_height = in[LABEL_HEIGHT];
    request.width = in[LABEL_PICTURE_WIDTH];
    request.height = in[LABEL_PICTURE_HEIGHT];
    (void)kg_place_labels(&request, &upper, box);
    for (int side = 0; side < 2; side++) {
        out[2 * side] = (float)box[side].x;
        out[2 * side + 1] = (float)box[side].y;
    }
    return upper;
}
