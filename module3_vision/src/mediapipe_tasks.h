/**
 * @file mediapipe_tasks.h
 * @brief C11 view of the part of the MediaPipe Tasks C interface we use.
 *
 * MediaPipe ships the library but no header with it, and the headers in its
 * source are not valid C. Struct layouts and signatures follow
 * mediapipe/tasks/c/ of version 0.10.35 (Apache 2.0); the sizes are checked
 * below. Another version may differ: check before changing the library in
 * download_deps.cmake.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_MEDIAPIPE_TASKS_H
#define KG_MEDIAPIPE_TASKS_H

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>

enum { MP_IMAGE_FORMAT_SRGB = 1, MP_RUNNING_MODE_VIDEO = 2 };
enum { MP_HOST_SYSTEM_LINUX = 1, MP_HOST_SYSTEM_WINDOWS = 3 };

typedef struct {
    const char *model_asset_buffer;
    unsigned int model_asset_buffer_count;
    const char *model_asset_path; /* UTF-8 */
    int delegate;                 /* 0 = CPU */
    int host_environment;
    int host_system;
    const char *host_version;
    const char *ca_bundle_path;
} mp_base_options_t;

typedef struct {
    float x, y, z;
    bool has_visibility;
    float visibility;
    bool has_presence;
    float presence;
    char *name;
} mp_landmark_t;

typedef struct {
    mp_landmark_t *landmarks;
    uint32_t landmarks_count;
} mp_landmarks_t;

typedef struct {
    void **segmentation_masks;
    uint32_t segmentation_masks_count;
    mp_landmarks_t *pose_landmarks; /* one entry per person */
    uint32_t pose_landmarks_count;
    mp_landmarks_t *pose_world_landmarks;
    uint32_t pose_world_landmarks_count;
} mp_pose_result_t;

typedef struct {
    mp_base_options_t base_options;
    int running_mode;
    int num_poses;
    float min_pose_detection_confidence;
    float min_pose_presence_confidence;
    float min_tracking_confidence;
    bool output_segmentation_masks;
    void (*result_callback)(int status, const mp_pose_result_t *result, void *image,
                            int64_t timestamp_ms);
} mp_pose_options_t;

static_assert(sizeof(void *) == 8, "MediaPipe is only available for 64-bit systems");
static_assert(sizeof(mp_base_options_t) == 56, "layout of BaseOptions");
static_assert(sizeof(mp_landmark_t) == 40, "layout of NormalizedLandmark");
static_assert(sizeof(mp_landmarks_t) == 16, "layout of NormalizedLandmarks");
static_assert(sizeof(mp_pose_result_t) == 48, "layout of PoseLandmarkerResult");
static_assert(sizeof(mp_pose_options_t) == 88, "layout of PoseLandmarkerOptions");

/* A status other than 0 is an error; *error then has a text for MpErrorFree. */
typedef struct {
    int (*create)(mp_pose_options_t *options, void **landmarker, char **error);
    int (*detect_for_video)(void *landmarker, void *image, const void *processing_options,
                            int64_t timestamp_ms, mp_pose_result_t *result, char **error);
    void (*close_result)(mp_pose_result_t *result);
    int (*close)(void *landmarker, char **error);
    int (*image_create)(int format, int width, int height, const uint8_t *pixels, int size,
                        void **image, char **error);
    void (*image_free)(void *image);
    void (*error_free)(void *error);
} mp_functions_t;

#endif /* KG_MEDIAPIPE_TASKS_H */
