/**
 * @file character_model.c
 * @brief Implementation of character_model.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "view3d/character_model.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    HEADER_BYTES = 24,
    MATERIAL_BYTES = 32,
    JOINT_BYTES = 40,
    VERTEX_BYTES = 36,
    INDEX_BYTES = 4,
    MATERIAL_NAME = 16,
    JOINT_NAME = 24,
    FORMAT_VERSION = 1
};

#define MAX_COORDINATE 3.0f /* metres; nothing of a person is further out */
#define MIN_SEGMENT 0.1f    /* metres between hip, knee and ankle         */

static const struct {
    const char *name;
    int parent;
} JOINTS[KG_JOINT_COUNT] = {
    [KG_JOINT_PELVIS] = { "pelvis", -1 },
    [KG_JOINT_SPINE] = { "spine", KG_JOINT_PELVIS },
    [KG_JOINT_CHEST] = { "chest", KG_JOINT_SPINE },
    [KG_JOINT_NECK] = { "neck", KG_JOINT_CHEST },
    [KG_JOINT_HEAD] = { "head", KG_JOINT_NECK },
    [KG_JOINT_THIGH_L] = { "thigh_l", KG_JOINT_PELVIS },
    [KG_JOINT_THIGH_R] = { "thigh_r", KG_JOINT_PELVIS },
    [KG_JOINT_SHANK_L] = { "shank_l", KG_JOINT_THIGH_L },
    [KG_JOINT_SHANK_R] = { "shank_r", KG_JOINT_THIGH_R },
    [KG_JOINT_FOOT_L] = { "foot_l", KG_JOINT_SHANK_L },
    [KG_JOINT_FOOT_R] = { "foot_r", KG_JOINT_SHANK_R },
    [KG_JOINT_TOE_L] = { "toe_l", KG_JOINT_FOOT_L },
    [KG_JOINT_TOE_R] = { "toe_r", KG_JOINT_FOOT_R },
    [KG_JOINT_UPPER_ARM_L] = { "upper_arm_l", KG_JOINT_CHEST },
    [KG_JOINT_UPPER_ARM_R] = { "upper_arm_r", KG_JOINT_CHEST },
    [KG_JOINT_FOREARM_L] = { "forearm_l", KG_JOINT_UPPER_ARM_L },
    [KG_JOINT_FOREARM_R] = { "forearm_r", KG_JOINT_UPPER_ARM_R },
    [KG_JOINT_HAND_L] = { "hand_l", KG_JOINT_FOREARM_L },
    [KG_JOINT_HAND_R] = { "hand_r", KG_JOINT_FOREARM_R },
};

typedef struct {
    const uint8_t *next;
    char *error;
    size_t error_size;
} reader_t;

int kg_joint_parent(int joint)
{
    return joint >= 0 && joint < KG_JOINT_COUNT ? JOINTS[joint].parent : -1;
}

const char *kg_joint_name(int joint)
{
    return joint >= 0 && joint < KG_JOINT_COUNT ? JOINTS[joint].name : "";
}

/** Writes the message; always false, so that a check can return it. */
#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static bool refuse(const reader_t *reader, const char *format, ...)
{
    if (reader->error != NULL && reader->error_size > 0) {
        va_list arguments;

        va_start(arguments, format);
        vsnprintf(reader->error, reader->error_size, format, arguments);
        va_end(arguments);
    }
    return false;
}

static uint32_t read_u32(reader_t *reader)
{
    const uint8_t *b = reader->next;

    reader->next += 4;
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static float read_f32(reader_t *reader)
{
    const uint32_t bits = read_u32(reader);
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

/** Reads a NUL padded name of printable ASCII; @p out has room for length + 1. */
static bool read_name(reader_t *reader, char *out, size_t length)
{
    size_t used = 0;

    memcpy(out, reader->next, length);
    out[length] = '\0';
    reader->next += length;
    used = strlen(out);
    for (size_t i = 0; i < used; i++) {
        if (out[i] <= ' ' || out[i] > '~') {
            out[0] = '\0';
            return false;
        }
    }
    return used > 0;
}

/** Reads @p count numbers and checks them; NaN fails every comparison. */
static bool read_numbers(reader_t *reader, float *out, int count, float low, float high)
{
    bool fine = true;

    for (int i = 0; i < count; i++) {
        out[i] = read_f32(reader);
        fine = fine && out[i] >= low && out[i] <= high;
    }
    return fine;
}

static bool read_materials(reader_t *reader, kg_character_model_t *model)
{
    for (int i = 0; i < model->material_count; i++) {
        kg_model_material_t *material = &model->material[i];

        if (!read_name(reader, material->name, MATERIAL_NAME)) {
            return refuse(reader, "Material %d has no usable name.", i);
        }
        if (!read_numbers(reader, material->color, 3, 0.0f, 1.0f)
            || !read_numbers(reader, &material->roughness, 1, 0.0f, 1.0f)) {
            return refuse(reader, "Material \"%s\" has values outside 0 to 1.", material->name);
        }
    }
    return true;
}

/** @p place receives the position in the model of each joint of the file. */
static bool read_joints(reader_t *reader, kg_character_model_t *model, int *place)
{
    bool found[KG_JOINT_COUNT] = { false };

    for (int i = 0; i < KG_JOINT_COUNT; i++) {
        char name[JOINT_NAME + 1];
        int joint = 0;
        int32_t parent;
        int parent_joint;

        if (!read_name(reader, name, JOINT_NAME)) {
            return refuse(reader, "Joint %d has no usable name.", i);
        }
        while (joint < KG_JOINT_COUNT && strcmp(name, JOINTS[joint].name) != 0) {
            joint++;
        }
        if (joint == KG_JOINT_COUNT || found[joint]) {
            return refuse(reader, "Joint \"%s\" is %s.", name,
                          joint == KG_JOINT_COUNT ? "unknown" : "there twice");
        }
        found[joint] = true;
        place[i] = joint;

        parent = (int32_t)read_u32(reader);
        if (parent < -1 || parent >= i) {
            return refuse(reader, "Joint \"%s\" comes before its parent.", name);
        }
        parent_joint = parent < 0 ? -1 : place[parent];
        if (parent_joint != JOINTS[joint].parent) {
            return refuse(reader, "Joint \"%s\" hangs on the wrong parent.", name);
        }
        if (!read_numbers(reader, model->joint[joint], 3, -MAX_COORDINATE, MAX_COORDINATE)) {
            return refuse(reader, "Joint \"%s\" has no usable position.", name);
        }
    }
    for (int side = 0; side < 2; side++) {
        const float hip = model->joint[KG_JOINT_THIGH_L + side][1];
        const float knee = model->joint[KG_JOINT_SHANK_L + side][1];
        const float ankle = model->joint[KG_JOINT_FOOT_L + side][1];

        if (hip - knee < MIN_SEGMENT || knee - ankle < MIN_SEGMENT || ankle < 0.0f) {
            return refuse(reader, "The %s leg does not stand upright.", side ? "right" : "left");
        }
    }
    if (model->joint[KG_JOINT_THIGH_L][0] <= model->joint[KG_JOINT_THIGH_R][0]) {
        return refuse(reader, "The left and the right leg are exchanged.");
    }
    return true;
}

static bool read_vertices(reader_t *reader, kg_character_model_t *model, const int *place)
{
    for (int i = 0; i < model->vertex_count; i++) {
        kg_model_vertex_t *vertex = &model->vertex[i];
        const float *n = vertex->normal;
        float length_squared;
        int sum = 0;

        if (!read_numbers(reader, vertex->position, 3, -MAX_COORDINATE, MAX_COORDINATE)) {
            return refuse(reader, "Vertex %d has no usable position.", i);
        }
        if (!read_numbers(reader, vertex->normal, 3, -1.01f, 1.01f)) {
            return refuse(reader, "Vertex %d has no usable normal.", i);
        }
        length_squared = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
        if (length_squared < 0.9f || length_squared > 1.1f) {
            return refuse(reader, "The normal of vertex %d does not have length 1.", i);
        }
        for (int k = 0; k < 4; k++) {
            const uint8_t joint = reader->next[k];

            if (joint >= KG_JOINT_COUNT) {
                return refuse(reader, "Vertex %d belongs to an unknown joint.", i);
            }
            vertex->joint[k] = (uint8_t)place[joint];
            vertex->weight[k] = reader->next[4 + k];
            sum += vertex->weight[k];
        }
        if (sum != 255) {
            return refuse(reader, "The joint weights of vertex %d add up to %d, not 255.", i, sum);
        }
        vertex->material = reader->next[8];
        vertex->occlusion = reader->next[9];
        if (vertex->material >= model->material_count) {
            return refuse(reader, "Vertex %d has an unknown material.", i);
        }
        vertex->muscle = reader->next[10];
        vertex->swell = reader->next[11];
        if (vertex->muscle >= KG_SHAPE_GIRDLE) {
            return refuse(reader, "Vertex %d belongs to an unknown muscle.", i);
        }
        reader->next += 12;
    }
    return true;
}

static bool read_indices(reader_t *reader, kg_character_model_t *model)
{
    for (int i = 0; i < model->index_count; i++) {
        model->index[i] = read_u32(reader);
        if (model->index[i] >= (uint32_t)model->vertex_count) {
            return refuse(reader, "Triangle %d uses a vertex that does not exist.", i / 3);
        }
    }
    return true;
}

static bool read_model(reader_t *reader, kg_character_model_t *model, size_t size)
{
    uint32_t version;
    uint32_t materials;
    uint32_t joints;
    uint32_t vertices;
    uint32_t indices;
    size_t expected;
    int place[KG_JOINT_COUNT];

    if (size < HEADER_BYTES || memcmp(reader->next, "KGM1", 4) != 0) {
        return refuse(reader, "This is not a character file.");
    }
    if (size > KG_MODEL_MAX_BYTES) {
        return refuse(reader, "The character file is larger than 6 MB.");
    }
    reader->next += 4;
    version = read_u32(reader);
    materials = read_u32(reader);
    joints = read_u32(reader);
    vertices = read_u32(reader);
    indices = read_u32(reader);
    if (version != FORMAT_VERSION) {
        return refuse(reader, "Version %lu of the character file is not supported.",
                      (unsigned long)version);
    }
    if (joints != KG_JOINT_COUNT) {
        return refuse(reader, "The character has %lu joints instead of %d.",
                      (unsigned long)joints, KG_JOINT_COUNT);
    }
    if (materials < 1 || materials > KG_MODEL_MAX_MATERIALS || vertices < 3
        || vertices > KG_MODEL_MAX_VERTICES || indices < 3 || indices > KG_MODEL_MAX_INDICES
        || indices % 3 != 0) {
        return refuse(reader, "The character has an unusable number of materials, vertices or "
                              "triangles.");
    }
    expected = HEADER_BYTES + (size_t)materials * MATERIAL_BYTES + (size_t)joints * JOINT_BYTES
               + (size_t)vertices * VERTEX_BYTES + (size_t)indices * INDEX_BYTES;
    if (size != expected) {
        return refuse(reader, "The character file is %s.",
                      size < expected ? "incomplete" : "longer than its content");
    }

    model->material_count = (int)materials;
    model->vertex_count = (int)vertices;
    model->index_count = (int)indices;
    model->vertex = malloc((size_t)vertices * sizeof(*model->vertex));
    model->index = malloc((size_t)indices * sizeof(*model->index));
    if (model->vertex == NULL || model->index == NULL) {
        return refuse(reader, "Not enough memory for the character.");
    }
    return read_materials(reader, model) && read_joints(reader, model, place)
           && read_vertices(reader, model, place) && read_indices(reader, model);
}

bool kg_character_model_parse(kg_character_model_t *model, const uint8_t *data, size_t size,
                              char *error, size_t error_size)
{
    reader_t reader = { data, error, error_size };

    memset(model, 0, sizeof(*model));
    if (error != NULL && error_size > 0) {
        error[0] = '\0';
    }
    if (data == NULL || !read_model(&reader, model, size)) {
        kg_character_model_free(model);
        return data == NULL ? refuse(&reader, "This is not a character file.") : false;
    }
    return true;
}

void kg_character_model_free(kg_character_model_t *model)
{
    free(model->vertex);
    free(model->index);
    memset(model, 0, sizeof(*model));
}
