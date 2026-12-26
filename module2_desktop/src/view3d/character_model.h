/**
 * @file character_model.h
 * @brief The 3D person: reader and checks of a character file (character.kgm).
 *
 * All numbers in the file are little endian and there is no padding:
 *
 *   header    "KGM1", u32 version (1), materials, joints, vertices, indices
 *   material  char name[16], f32 r, g, b (sRGB), f32 roughness
 *   joint     char name[24], i32 parent (-1 = root), f32 x, y, z
 *   vertex    f32 position[3], f32 normal[3], u8 joint[4], u8 weight[4],
 *             u8 material, u8 occlusion, u8 muscle, u8 swell
 *   index     u32, three per triangle, counter-clockwise = front
 *
 * Metres, y up, soles on y = 0, looking towards +z, the person's left is +x.
 *
 * A file is used completely or not at all: everything the drawing code relies on
 * is checked here, so a damaged file can never lead to a wild memory access.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_CHARACTER_MODEL_H
#define KG_CHARACTER_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The joints. A model always has all of them in this order, whatever the order in
 * the file was; the right side follows the left one.
 */
enum {
    KG_JOINT_PELVIS,
    KG_JOINT_SPINE,
    KG_JOINT_CHEST,
    KG_JOINT_NECK,
    KG_JOINT_HEAD,
    KG_JOINT_THIGH_L,
    KG_JOINT_THIGH_R,
    KG_JOINT_SHANK_L,
    KG_JOINT_SHANK_R,
    KG_JOINT_FOOT_L,
    KG_JOINT_FOOT_R,
    KG_JOINT_TOE_L,
    KG_JOINT_TOE_R,
    KG_JOINT_UPPER_ARM_L,
    KG_JOINT_UPPER_ARM_R,
    KG_JOINT_FOREARM_L,
    KG_JOINT_FOREARM_R,
    KG_JOINT_HAND_L,
    KG_JOINT_HAND_R,
    KG_JOINT_COUNT
};

/**
 * Muscles that change their shape with the pose; a vertex with x > 0 belongs to the left one.
 */
enum {
    KG_MUSCLE_NONE,
    KG_MUSCLE_QUADRICEPS,
    KG_MUSCLE_HAMSTRINGS,
    KG_MUSCLE_CALF,
    KG_MUSCLE_GLUTEUS,
    KG_MUSCLE_BICEPS,
    KG_MUSCLE_DELTOID,
    KG_SHAPE_GIRDLE, /**< No muscle: how far the shoulder blade has turned with a raised arm */
    KG_MUSCLE_COUNT
};

#define KG_MODEL_MAX_MATERIALS 16
#define KG_MODEL_MAX_VERTICES 100000
#define KG_MODEL_MAX_INDICES 360000 /* 120,000 triangles */
#define KG_MODEL_MAX_BYTES (6 * 1024 * 1024)
#define KG_MODEL_SWELL 0.020 /* metres */

typedef struct {
    char name[17];
    float color[3]; /**< sRGB, 0 to 1 */
    float roughness;
} kg_model_material_t;

/** 36 bytes, handed to the graphics card as it is. */
typedef struct {
    float position[3];
    float normal[3];
    uint8_t joint[4];
    uint8_t weight[4]; /**< The sum is 255 */
    uint8_t material;
    uint8_t occlusion; /**< 0 dark to 255 open */
    uint8_t muscle;    /**< KG_MUSCLE_...        */
    uint8_t swell;     /**< How far a tense muscle moves it outwards; 255 = KG_MODEL_SWELL */
} kg_model_vertex_t;

typedef struct {
    int material_count;
    int vertex_count;
    int index_count;
    kg_model_material_t material[KG_MODEL_MAX_MATERIALS];
    float joint[KG_JOINT_COUNT][3]; /**< Joint centres in the bind pose */
    kg_model_vertex_t *vertex;      /**< Allocated                      */
    uint32_t *index;                /**< Allocated                      */
} kg_character_model_t;

/** The joint above @p joint, -1 for the pelvis. Always smaller than @p joint. */
int kg_joint_parent(int joint);

/** Name of a joint in the file, e.g. "shank_l". */
const char *kg_joint_name(int joint);

/**
 * @brief Reads a character file that is in memory.
 *
 * @param model  Filled on success and emptied on failure; free it with
 *               kg_character_model_free().
 * @param error  Receives a message (English) on failure; may be NULL.
 */
bool kg_character_model_parse(kg_character_model_t *model, const uint8_t *data, size_t size,
                              char *error, size_t error_size);

/** Frees the arrays; harmless on an empty model. */
void kg_character_model_free(kg_character_model_t *model);

#ifdef __cplusplus
}
#endif

#endif /* KG_CHARACTER_MODEL_H */
