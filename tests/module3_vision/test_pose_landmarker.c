/**
 * @file test_pose_landmarker.c
 * @brief Tests of the MediaPipe loader.
 *
 * The parts that need the MediaPipe library and the model are skipped with a
 * message if module3_vision/download_deps.cmake was not run. The comparison
 * with Python on recorded pictures is described in docs/porting/vision_mobile.md.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_test.h"

#include "pose_landmarker.h"
#include "runtime_files.h"
#include "tool_util.h"

static const kg_pose_options_t defaults = { NULL, 0.5, 0.5 };

static void test_missing_model_gives_a_clear_error(void)
{
    kg_pose_options_t options = defaults;
    kg_pose_landmarker_t *landmarker = (kg_pose_landmarker_t *)&options;
    char error[KG_POSE_ERROR_SIZE];

    options.model_path = "no such folder/missing.task";
    CHECK(kg_pose_landmarker_create(&options, &landmarker, error) == KG_POSE_NO_MODEL);
    CHECK(landmarker == NULL);
    CHECK(strstr(error, "missing.task") != NULL);
    CHECK(strstr(error, "download_deps.cmake") != NULL);
    kg_pose_landmarker_destroy(NULL); /* allowed */
}

static void test_runtime_file_that_does_not_exist(void)
{
    char path[1024];

    CHECK(!kg_runtime_file("no such file.bin", path, sizeof path));
    CHECK(strstr(path, "no such file.bin") != NULL);
    CHECK(!kg_file_exists("no such file.bin"));
}

/* A file that is no model: an error message, not a crash. Non-ASCII name. */
static void test_broken_model(void)
{
    const char *path = "kg_test_k\xc4\xb1r\xc4\xb1k.task";
    kg_pose_options_t options = defaults;
    kg_pose_landmarker_t *landmarker = NULL;
    char error[KG_POSE_ERROR_SIZE];

    FILE *f = tool_fopen(path, "wb");
    if (!CHECK(f != NULL)) {
        return;
    }
    fputs("this is not a model", f);
    fclose(f);
    CHECK(kg_file_exists(path));
    options.model_path = path;
    CHECK(kg_pose_landmarker_create(&options, &landmarker, error) == KG_POSE_FAILED);
    CHECK(landmarker == NULL);
    CHECK(strlen(error) > 20);
}

static void test_picture_without_a_person(void)
{
    enum { W = 64, H = 48 };
    static uint8_t rgb[W * H * 3];
    static kg_pose_t pose;
    kg_pose_landmarker_t *landmarker = NULL;
    char error[KG_POSE_ERROR_SIZE];

    if (!CHECK(kg_pose_landmarker_create(&defaults, &landmarker, error) == KG_POSE_OK)) {
        printf("        %s\n", error);
        return;
    }
    /* Equal and decreasing times are moved forward instead of refused. */
    const int64_t times[] = { 0, 33, 33, 10, 100 };
    for (size_t i = 0; i < sizeof times / sizeof times[0]; i++) {
        pose.found = pose.has_world = true;
        CHECK(kg_pose_landmarker_detect(landmarker, rgb, W, H, times[i], &pose, error)
              == KG_POSE_OK);
        CHECK(!pose.found && !pose.has_world);
    }
    CHECK(kg_pose_landmarker_detect(landmarker, rgb, 0, 0, 200, &pose, error) == KG_POSE_FAILED);
    CHECK(strlen(error) > 0);
    kg_pose_landmarker_destroy(landmarker);
}

int main(void)
{
    char path[1024];

    test_missing_model_gives_a_clear_error();
    test_runtime_file_that_does_not_exist();
    if (kg_runtime_file(KG_DEFAULT_MODEL, path, sizeof path)) {
        test_broken_model();
        test_picture_without_a_person();
    } else {
        printf("skipped: MediaPipe tests, run '" KG_DOWNLOAD_COMMAND "'\n");
    }
    return kg_test_result("pose_landmarker");
}
