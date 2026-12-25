/**
 * @file test_view3d_person.h
 * @brief A person made of capsules as a character file in memory, for the tests of
 * the 3D view.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef TEST_VIEW3D_PERSON_H
#define TEST_VIEW3D_PERSON_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "view3d/character_model.h"

#define PERSON_BYTES (6 * 1024 * 1024)
#define PERSON_HEADER 24
#define PERSON_MATERIAL 32
#define PERSON_JOINT 40
#define PERSON_VERTEX 36

typedef struct {
    uint8_t *data; /**< PERSON_BYTES are allocated */
    size_t size;
    size_t joints; /**< Where these parts start */
    size_t vertices;
    size_t indices;
    int vertex_count;
    int index_count;
} person_t;

static inline void put_u32(uint8_t *at, uint32_t value)
{
    for (int i = 0; i < 4; i++) {
        at[i] = (uint8_t)(value >> (8 * i));
    }
}

static inline void put_f32(uint8_t *at, double value)
{
    const float number = (float)value;
    uint32_t bits;

    memcpy(&bits, &number, sizeof(bits));
    put_u32(at, bits);
}

typedef struct {
    const char *name;
    int parent;
    double x, y, z;
} person_joint_t;

/* In the order of the file format, which is not the order of the model. The knee is a little
 * in front of the line from the hip to the ankle, as in a real person. */
static const person_joint_t PERSON_JOINTS[KG_JOINT_COUNT] = {
    { "pelvis", -1, 0.0, 0.96, 0.0 },
    { "spine", 0, 0.0, 1.07, -0.01 },
    { "chest", 1, 0.0, 1.24, -0.015 },
    { "neck", 2, 0.0, 1.48, -0.02 },
    { "head", 3, 0.0, 1.57, 0.0 },
    { "thigh_l", 0, 0.09, 0.92, 0.0 },
    { "shank_l", 5, 0.095, 0.50, 0.012 },
    { "foot_l", 6, 0.10, 0.085, -0.025 },
    { "toe_l", 7, 0.10, 0.03, 0.12 },
    { "thigh_r", 0, -0.09, 0.92, 0.0 },
    { "shank_r", 9, -0.095, 0.50, 0.012 },
    { "foot_r", 10, -0.10, 0.085, -0.025 },
    { "toe_r", 11, -0.10, 0.03, 0.12 },
    { "upper_arm_l", 2, 0.19, 1.42, -0.02 },
    { "forearm_l", 13, 0.225, 1.13, -0.03 },
    { "hand_l", 14, 0.255, 0.88, -0.01 },
    { "upper_arm_r", 2, -0.19, 1.42, -0.02 },
    { "forearm_r", 16, -0.225, 1.13, -0.03 },
    { "hand_r", 17, -0.255, 0.88, -0.01 },
};

/** A capsule from a to b; near a it also moves with joint @p before. */
static inline void add_capsule(person_t *person, uint8_t *indices, const double a[3],
                               const double b[3], double radius, int joint, int before,
                               int material, int around, int rings)
{
    const double pi = 3.14159265358979323846;
    const uint32_t first = (uint32_t)person->vertex_count;
    double d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
    const double length = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    double u[3];
    double v[3];
    double n;

    for (int i = 0; i < 3; i++) {
        d[i] /= length;
    }
    /* u = d x X (or d x Z for a capsule along x), v = d x u */
    if (fabs(d[0]) < 0.9) {
        u[0] = 0.0, u[1] = d[2], u[2] = -d[1];
    } else {
        u[0] = d[1], u[1] = -d[0], u[2] = 0.0;
    }
    n = sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (int i = 0; i < 3; i++) {
        u[i] /= n;
    }
    v[0] = d[1] * u[2] - d[2] * u[1];
    v[1] = d[2] * u[0] - d[0] * u[2];
    v[2] = d[0] * u[1] - d[1] * u[0];

    for (int r = 0; r < rings; r++) {
        const bool lower = r < rings / 2;
        const double latitude = pi / 2.0 * (lower ? r - (rings / 2 - 1) : r - rings / 2)
                                / (rings / 2 - 1);
        const double along = radius * sin(latitude) + (lower ? 0.0 : length);
        const double wide = cos(latitude);
        /* The skin of a joint bends over about one radius. */
        const double part = before < 0 ? 1.0 : fmin(1.0, fmax(0.0, 0.5 + 0.5 * along / radius));
        const int weight = (int)lround(255.0 * part);

        for (int s = 0; s < around; s++) {
            const double c = cos(2.0 * pi * s / around);
            const double t = sin(2.0 * pi * s / around);
            uint8_t *at = person->data + person->vertices
                          + (size_t)person->vertex_count * PERSON_VERTEX;

            for (int i = 0; i < 3; i++) {
                const double out = wide * (c * u[i] + t * v[i]);

                put_f32(at + 4 * i, a[i] + along * d[i] + radius * out);
                put_f32(at + 12 + 4 * i, out + sin(latitude) * d[i]);
            }
            memset(at + 24, 0, 12);
            at[24] = (uint8_t)joint;
            at[25] = (uint8_t)(before < 0 ? 0 : before);
            at[28] = (uint8_t)weight;
            at[29] = (uint8_t)(255 - weight);
            at[32] = (uint8_t)material;
            at[33] = 230;
            person->vertex_count++;
        }
    }
    for (uint32_t r = 0; r + 1 < (uint32_t)rings; r++) {
        for (uint32_t s = 0; s < (uint32_t)around; s++) {
            const uint32_t p = first + r * around + s;
            const uint32_t q = first + r * around + (s + 1) % around;
            const uint32_t triangle[6] = { p, q, p + around, q, q + around, p + around };

            for (int i = 0; i < 6; i++) {
                put_u32(indices + 4 * person->index_count++, triangle[i]);
            }
        }
    }
}

/** Every part has @p rings (an even number) of @p around vertices. */
static inline person_t make_fine_person(int around, int rings)
{
    static const struct {
        const char *name;
        double r, g, b, roughness;
    } materials[] = { { "skin", 0.80, 0.60, 0.48, 0.55 },   { "shirt", 0.42, 0.52, 0.60, 0.9 },
                      { "shorts", 0.16, 0.20, 0.27, 0.85 }, { "shoe", 0.75, 0.76, 0.78, 0.6 },
                      { "hair", 0.16, 0.11, 0.08, 0.5 } };
    enum { MATERIALS = sizeof(materials) / sizeof(materials[0]) };
    static const struct {
        int joint, end; /* end = -1: use the point */
        double x, y, z, radius;
        int material;
    } parts[] = {
        { 0, 1, 0, 0, 0, 0.13, 2 },        { 1, 2, 0, 0, 0, 0.125, 1 },
        { 2, -1, 0.0, 1.38, -0.02, 0.135, 1 }, { 3, 4, 0, 0, 0, 0.055, 0 },
        { 4, -1, 0.0, 1.655, 0.02, 0.095, 0 }, { 5, 6, 0, 0, 0, 0.072, 0 },
        { 6, 7, 0, 0, 0, 0.05, 0 },        { 7, -1, 0.10, 0.045, 0.11, 0.045, 3 },
        { 9, 10, 0, 0, 0, 0.072, 0 },      { 10, 11, 0, 0, 0, 0.05, 0 },
        { 11, -1, -0.10, 0.045, 0.11, 0.045, 3 }, { 13, 14, 0, 0, 0, 0.045, 1 },
        { 14, 15, 0, 0, 0, 0.036, 0 },     { 15, -1, 0.265, 0.79, 0.0, 0.035, 0 },
        { 16, 17, 0, 0, 0, 0.045, 1 },     { 17, 18, 0, 0, 0, 0.036, 0 },
        { 18, -1, -0.265, 0.79, 0.0, 0.035, 0 },
    };
    person_t person;
    uint8_t *indices = (uint8_t *)malloc(PERSON_BYTES);
    uint8_t *at;

    memset(&person, 0, sizeof(person));
    person.data = (uint8_t *)calloc(1, PERSON_BYTES);
    if (person.data == NULL || indices == NULL) {
        exit(1);
    }
    person.joints = PERSON_HEADER + MATERIALS * PERSON_MATERIAL;
    person.vertices = person.joints + KG_JOINT_COUNT * PERSON_JOINT;
    for (int i = 0; i < MATERIALS; i++) {
        at = person.data + PERSON_HEADER + i * PERSON_MATERIAL;
        memcpy(at, materials[i].name, strlen(materials[i].name));
        put_f32(at + 16, materials[i].r);
        put_f32(at + 20, materials[i].g);
        put_f32(at + 24, materials[i].b);
        put_f32(at + 28, materials[i].roughness);
    }
    for (int i = 0; i < KG_JOINT_COUNT; i++) {
        at = person.data + person.joints + i * PERSON_JOINT;
        memcpy(at, PERSON_JOINTS[i].name, strlen(PERSON_JOINTS[i].name));
        put_u32(at + 24, (uint32_t)PERSON_JOINTS[i].parent);
        put_f32(at + 28, PERSON_JOINTS[i].x);
        put_f32(at + 32, PERSON_JOINTS[i].y);
        put_f32(at + 36, PERSON_JOINTS[i].z);
    }
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        const person_joint_t *joint = &PERSON_JOINTS[parts[i].joint];
        double a[3] = { joint->x, joint->y, joint->z };
        double b[3] = { parts[i].x, parts[i].y, parts[i].z };
        const bool foot = parts[i].material == 3;

        if (parts[i].end >= 0) {
            b[0] = PERSON_JOINTS[parts[i].end].x;
            b[1] = PERSON_JOINTS[parts[i].end].y;
            b[2] = PERSON_JOINTS[parts[i].end].z;
        }
        if (foot) { /* flat on the floor, from the heel */
            a[1] = b[1];
            a[2] -= 0.02;
        }
        add_capsule(&person, indices, a, b, parts[i].radius, parts[i].joint,
                    foot ? -1 : joint->parent, parts[i].material, around, rings);
    }
    person.indices = person.vertices + (size_t)person.vertex_count * PERSON_VERTEX;
    person.size = person.indices + (size_t)person.index_count * 4;
    memcpy(person.data + person.indices, indices, (size_t)person.index_count * 4);
    free(indices);

    memcpy(person.data, "KGM1", 4);
    put_u32(person.data + 4, 1);
    put_u32(person.data + 8, MATERIALS);
    put_u32(person.data + 12, KG_JOINT_COUNT);
    put_u32(person.data + 16, (uint32_t)person.vertex_count);
    put_u32(person.data + 20, (uint32_t)person.index_count);
    return person;
}

static inline person_t make_person(void)
{
    return make_fine_person(20, 14);
}

/** The whole content of a file with a UTF-8 path; NULL if it does not exist. */
static inline uint8_t *read_file(const char *path, size_t *size)
{
    uint8_t *data;
#ifdef _WIN32
    wchar_t wide[1024];
    FILE *file = MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1024) > 0 ? _wfopen(wide, L"rb")
                                                                           : NULL;
#else
    FILE *file = fopen(path, "rb");
#endif

    if (file == NULL) {
        return NULL;
    }
    data = (uint8_t *)malloc(KG_MODEL_MAX_BYTES + 1);
    if (data == NULL) {
        exit(1);
    }
    *size = fread(data, 1, KG_MODEL_MAX_BYTES + 1, file);
    fclose(file);
    return data;
}

#endif /* TEST_VIEW3D_PERSON_H */
