/**
 * @file test_view3d_model.c
 * @brief Tests of the character file reader, mostly with damaged files.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_test.h"
#include "test_view3d_person.h"
#include "view3d/character_model.h"

static person_t person;

static bool accepted(const uint8_t *data, size_t size)
{
    kg_character_model_t model;
    char error[200] = "x";
    const bool fine = kg_character_model_parse(&model, data, size, error, sizeof(error));

    /* Either a complete model or an empty one with a reason. */
    if (fine) {
        CHECK(error[0] == '\0' && model.vertex != NULL && model.index != NULL);
    } else {
        CHECK(strlen(error) > 10 && model.vertex == NULL && model.index == NULL);
        CHECK(model.vertex_count == 0);
    }
    kg_character_model_free(&model);
    return fine;
}

/** The file with some bytes exchanged must be refused; the bytes are put back. */
static bool refused_with(size_t offset, const void *bytes, size_t count)
{
    uint8_t before[64];
    bool refused;

    memcpy(before, person.data + offset, count);
    memcpy(person.data + offset, bytes, count);
    refused = !accepted(person.data, person.size);
    memcpy(person.data + offset, before, count);
    return refused;
}

static bool refused_u32(size_t offset, uint32_t value)
{
    uint8_t bytes[4];

    put_u32(bytes, value);
    return refused_with(offset, bytes, 4);
}

static bool refused_f32(size_t offset, double value)
{
    uint8_t bytes[4];

    put_f32(bytes, value);
    return refused_with(offset, bytes, 4);
}

static void test_good_file(void)
{
    kg_character_model_t model;
    int turned_over = 0;

    CHECK(kg_character_model_parse(&model, person.data, person.size, NULL, 0));
    CHECK(model.vertex_count == person.vertex_count && model.index_count == person.index_count);
    CHECK(model.material_count == 5);
    CHECK_TEXT(model.material[0].name, "skin");
    CHECK_NEAR(model.material[1].color[2], 0.60, 1e-6);
    CHECK_NEAR(model.material[1].roughness, 0.9, 1e-6);
    /* The joints are sorted: everything is found under its number. */
    for (int i = 0; i < KG_JOINT_COUNT; i++) {
        for (int j = 0; j < KG_JOINT_COUNT; j++) {
            if (strcmp(kg_joint_name(j), PERSON_JOINTS[i].name) == 0) {
                CHECK_NEAR(model.joint[j][0], PERSON_JOINTS[i].x, 1e-6);
                CHECK_NEAR(model.joint[j][1], PERSON_JOINTS[i].y, 1e-6);
                CHECK_NEAR(model.joint[j][2], PERSON_JOINTS[i].z, 1e-6);
            }
        }
        CHECK(kg_joint_parent(i) < i);
    }
    CHECK(kg_joint_parent(-1) == -1 && kg_joint_parent(99) == -1);
    CHECK_TEXT(kg_joint_name(99), "");
    for (int i = 0; i < model.index_count; i += 3) {
        const float *a = model.vertex[model.index[i]].position;
        const float *b = model.vertex[model.index[i + 1]].position;
        const float *c = model.vertex[model.index[i + 2]].position;
        const float *n = model.vertex[model.index[i]].normal;
        const float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
        const float v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };

        turned_over += n[0] * (u[1] * v[2] - u[2] * v[1]) + n[1] * (u[2] * v[0] - u[0] * v[2])
                           + n[2] * (u[0] * v[1] - u[1] * v[0])
                       < -1e-9f;
    }
    CHECK(turned_over == 0);
    kg_character_model_free(&model);
    kg_character_model_free(&model); /* twice is harmless */
}

static void test_wrong_size(void)
{
    /* Cut off at every place of the head and at many places of the rest. */
    for (size_t size = 0; size < person.size; size += size < person.vertices ? 1 : 997) {
        if (!CHECK(!accepted(person.data, size))) {
            break;
        }
    }
    CHECK(!accepted(person.data, person.size - 1));
    CHECK(!accepted(person.data, person.size + 1));
    CHECK(!accepted(NULL, 0));
}

static void test_wrong_header(void)
{
    CHECK(refused_with(0, "KGM2", 4));
    CHECK(refused_u32(4, 2));
    CHECK(refused_u32(8, 0) && refused_u32(8, KG_MODEL_MAX_MATERIALS + 1));
    CHECK(refused_u32(12, 18) && refused_u32(12, 20) && refused_u32(12, 0xFFFFFFFFu));
    CHECK(refused_u32(16, 0) && refused_u32(16, 0xFFFFFFFFu));
    CHECK(refused_u32(16, KG_MODEL_MAX_VERTICES + 1));
    CHECK(refused_u32(16, (uint32_t)person.vertex_count - 1));
    CHECK(refused_u32(20, 0) && refused_u32(20, (uint32_t)person.index_count + 1));
    CHECK(refused_u32(20, KG_MODEL_MAX_INDICES + 3) && refused_u32(20, 0xFFFFFFFFu));
}

static void test_wrong_content(void)
{
    const size_t material = PERSON_HEADER;
    const size_t vertex = person.vertices + 100 * PERSON_VERTEX;
    const size_t shank = person.joints + 6 * PERSON_JOINT;
    const double inf = INFINITY;

    CHECK(refused_with(material, "\0", 1) && refused_with(material, "a b", 3));
    CHECK(refused_f32(material + 16, NAN) && refused_f32(material + 20, -0.1));
    CHECK(refused_f32(material + 28, 1.1));

    CHECK(refused_with(shank, "shank_x", 7) && refused_with(shank, "thigh_l", 7));
    CHECK(refused_u32(shank + 24, 6) && refused_u32(shank + 24, 7)); /* itself, a later one */
    CHECK(refused_u32(shank + 24, 0) && refused_u32(shank + 24, 0xFFFFFFFFu));
    CHECK(refused_u32(shank + 24, 0x80000000u));
    CHECK(refused_f32(shank + 32, NAN) && refused_f32(shank + 32, 1.2));
    CHECK(refused_f32(shank + 28, inf));
    CHECK(refused_f32(person.joints + 5 * PERSON_JOINT + 28, -0.2)); /* the hips exchanged */

    CHECK(refused_f32(vertex, NAN) && refused_f32(vertex + 4, inf) && refused_f32(vertex + 8, 9.0));
    CHECK(refused_f32(vertex + 12, NAN) && refused_f32(vertex + 16, 1.5));
    CHECK(refused_with(vertex + 12, "\0\0\0\0\0\0\0\0\0\0\0\0", 12)); /* no direction */
    CHECK(refused_with(vertex + 24, "\x13", 1) && refused_with(vertex + 27, "\xFF", 1));
    CHECK(refused_with(vertex + 28, "\x01\x01\x01\x01", 4));
    CHECK(refused_with(vertex + 28, "\xFF\xFF\xFF\xFF", 4));
    CHECK(refused_with(vertex + 32, "\x05", 1) && refused_with(vertex + 35, "\x01", 1));

    CHECK(refused_u32(person.indices + 40, (uint32_t)person.vertex_count));
    CHECK(refused_u32(person.size - 4, 0xFFFFFFFFu));
    CHECK(accepted(person.data, person.size)); /* everything was put back */
}

static void test_large_files(void)
{
    person_t fine = make_fine_person(70, 50); /* near the limit, with 32 bit indices */
    uint8_t *huge = (uint8_t *)calloc(1, KG_MODEL_MAX_BYTES + 1);

    CHECK(fine.index_count > 3 * 115000 && fine.index_count <= KG_MODEL_MAX_INDICES);
    CHECK(accepted(fine.data, fine.size));
    free(fine.data);
    fine = make_fine_person(74, 50);
    CHECK(fine.index_count > KG_MODEL_MAX_INDICES && !accepted(fine.data, fine.size));
    if (CHECK(huge != NULL)) {
        memcpy(huge, fine.data, fine.size);
        CHECK(!accepted(huge, KG_MODEL_MAX_BYTES + 1));
    }
    free(huge);
    free(fine.data);
}

/** Damaged bytes anywhere: refused or harmless, never a crash or a wild index. */
static void test_random_damage(void)
{
    uint32_t random = 12345;
    int survived = 0;

    for (int run = 0; run < 1500; run++) {
        kg_character_model_t model;
        size_t offset;
        uint8_t before;

        random = random * 1664525u + 1013904223u;
        offset = run % 2 == 0 ? (random >> 8) % person.vertices : (random >> 4) % person.size;
        before = person.data[offset];
        person.data[offset] ^= (uint8_t)(1u << (random >> 29));
        if (kg_character_model_parse(&model, person.data, person.size, NULL, 0)) {
            survived++;
            for (int i = 0; i < model.index_count; i++) {
                if (model.index[i] >= (uint32_t)model.vertex_count) {
                    CHECK(!"an index outside the vertices");
                }
            }
            for (int i = 0; i < model.vertex_count; i++) {
                for (int k = 0; k < 4; k++) {
                    if (model.vertex[i].joint[k] >= KG_JOINT_COUNT) {
                        CHECK(!"an unknown joint");
                    }
                }
            }
        }
        kg_character_model_free(&model);
        person.data[offset] = before;
    }
    CHECK(survived > 0 && survived < 1500);
}

static void test_real_character(void)
{
    size_t size = 0;
    uint8_t *data = read_file(KG_DESKTOP_ASSETS "/character.kgm", &size);
    kg_character_model_t model;
    char error[200];

    if (data == NULL) {
        printf("  (no character.kgm yet)\n");
        return;
    }
    if (!CHECK(kg_character_model_parse(&model, data, size, error, sizeof(error)))) {
        printf("        %s\n", error);
    }
    kg_character_model_free(&model);
    free(data);
}

int main(void)
{
    person = make_person();
    test_good_file();
    test_wrong_size();
    test_wrong_header();
    test_wrong_content();
    test_large_files();
    test_random_damage();
    test_real_character();
    free(person.data);
    return kg_test_result("view3d_model");
}
