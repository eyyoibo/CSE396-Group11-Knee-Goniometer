/**
 * @file pose_landmarker.c
 * @brief MediaPipe Pose Landmarker, see pose_landmarker.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "pose_landmarker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mediapipe_tasks.h"
#include "runtime_files.h"

#ifdef _WIN32
#include <windows.h>
#define LIBRARY_NAME "libmediapipe.dll"
#define HOST_SYSTEM MP_HOST_SYSTEM_WINDOWS
typedef HMODULE library_t;
#else
#include <dlfcn.h>
#define LIBRARY_NAME "libmediapipe.so"
#define HOST_SYSTEM MP_HOST_SYSTEM_LINUX
typedef void *library_t;
#endif

#define PATH_SIZE 4096

struct kg_pose_landmarker {
    library_t library;
    mp_functions_t mp;
    void *handle;
    int64_t last_ms;
};

/* ------------------------------------------------------------- the library */

static library_t open_library(const char *path, char *error, size_t size)
{
#ifdef _WIN32
    wchar_t wide[PATH_SIZE];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, PATH_SIZE) == 0) {
        (void)snprintf(error, size, "The path of the MediaPipe library is not valid: '%.600s'", path);
        return NULL;
    }
    library_t library = LoadLibraryW(wide);
    if (library == NULL) {
        (void)snprintf(error, size, "Could not load '%.600s' (Windows error %lu).", path,
                       GetLastError());
    }
#else
    library_t library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (library == NULL) {
        (void)snprintf(error, size, "Could not load '%.500s': %.300s", path, dlerror());
    }
#endif
    return library;
}

/* ISO C has no conversion from an object to a function pointer, so the address
 * is copied into the function pointer @p out. */
static bool find_function(library_t library, const char *name, void *out, char *error, size_t size)
{
#ifdef _WIN32
    const FARPROC address = GetProcAddress(library, name);
#else
    void *address = dlsym(library, name);
#endif
    if (address == NULL) {
        (void)snprintf(error, size, "%s has no function %s (other MediaPipe version?).",
                       LIBRARY_NAME, name);
        return false;
    }
    memcpy(out, &address, sizeof address);
    return true;
}

static bool load_functions(library_t library, mp_functions_t *mp, char *error, size_t size)
{
    return find_function(library, "MpPoseLandmarkerCreate", &mp->create, error, size)
           && find_function(library, "MpPoseLandmarkerDetectForVideo", &mp->detect_for_video,
                            error, size)
           && find_function(library, "MpPoseLandmarkerCloseResult", &mp->close_result, error, size)
           && find_function(library, "MpPoseLandmarkerClose", &mp->close, error, size)
           && find_function(library, "MpImageCreateFromUint8Data", &mp->image_create, error, size)
           && find_function(library, "MpImageFree", &mp->image_free, error, size)
           && find_function(library, "MpErrorFree", &mp->error_free, error, size);
}

/* Formats MediaPipe's message and frees it. */
static void take_error(const mp_functions_t *mp, const char *what, int status, char *text,
                       char *error)
{
    (void)snprintf(error, KG_POSE_ERROR_SIZE, "%s (MediaPipe status %d): %s", what, status,
                   text != NULL ? text : "no details");
    if (text != NULL) {
        mp->error_free(text);
    }
}

/* ---------------------------------------------------------- the landmarker */

bool kg_pose_model_path(const kg_pose_options_t *options, char *out, size_t size)
{
    if (options->model_path != NULL && options->model_path[0] != '\0') {
        (void)snprintf(out, size, "%s", options->model_path);
        return kg_file_exists(out);
    }
    return kg_runtime_file(KG_DEFAULT_MODEL, out, size);
}

kg_pose_status_t kg_pose_landmarker_create(const kg_pose_options_t *options,
                                           kg_pose_landmarker_t **out,
                                           char error[KG_POSE_ERROR_SIZE])
{
    char model[PATH_SIZE], library[PATH_SIZE], reason[KG_POSE_ERROR_SIZE - 128];

    *out = NULL;
    error[0] = '\0';
    if (!kg_pose_model_path(options, model, sizeof model)) {
        (void)snprintf(error, KG_POSE_ERROR_SIZE,
                       "Pose model not found at '%.700s'. Run '" KG_DOWNLOAD_COMMAND
                       "' once, or choose another model file.", model);
        return KG_POSE_NO_MODEL;
    }
    if (!kg_runtime_file(LIBRARY_NAME, library, sizeof library)) {
        (void)snprintf(error, KG_POSE_ERROR_SIZE,
                       "%s not found. Run '" KG_DOWNLOAD_COMMAND "' once.", LIBRARY_NAME);
        return KG_POSE_NO_LIBRARY;
    }

    kg_pose_landmarker_t *self = calloc(1, sizeof *self);
    if (self == NULL) {
        (void)snprintf(error, KG_POSE_ERROR_SIZE, "Out of memory.");
        return KG_POSE_FAILED;
    }
    self->last_ms = -1;
    self->library = open_library(library, reason, sizeof reason);
    if (self->library == NULL
        || !load_functions(self->library, &self->mp, reason, sizeof reason)) {
        (void)snprintf(error, KG_POSE_ERROR_SIZE, "%s", reason);
        kg_pose_landmarker_destroy(self);
        return KG_POSE_NO_LIBRARY;
    }

    mp_pose_options_t mp_options;
    memset(&mp_options, 0, sizeof mp_options);
    mp_options.base_options.model_asset_path = model;
    mp_options.base_options.host_system = HOST_SYSTEM;
    mp_options.base_options.host_version = "";
    mp_options.base_options.ca_bundle_path = "";
    mp_options.running_mode = MP_RUNNING_MODE_VIDEO;
    mp_options.num_poses = 1;
    mp_options.min_pose_detection_confidence = (float)options->min_detection;
    mp_options.min_pose_presence_confidence = (float)options->min_detection;
    mp_options.min_tracking_confidence = (float)options->min_tracking;

    char *text = NULL;
    const int status = self->mp.create(&mp_options, &self->handle, &text);
    if (status != 0) {
        self->handle = NULL;
        take_error(&self->mp, "Could not load the pose model", status, text, error);
        kg_pose_landmarker_destroy(self);
        return KG_POSE_FAILED;
    }
    *out = self;
    return KG_POSE_OK;
}

/* Copies the first person; false if there is none. */
static bool copy_landmarks(const mp_landmarks_t *people, uint32_t count,
                           kg_landmark_t out[KG_LANDMARK_COUNT])
{
    if (count == 0 || people[0].landmarks_count != KG_LANDMARK_COUNT) {
        return false;
    }
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        const mp_landmark_t *in = &people[0].landmarks[i];
        out[i].x = in->x;
        out[i].y = in->y;
        out[i].z = in->z;
        out[i].visibility = in->has_visibility ? in->visibility : 0.0;
    }
    return true;
}

kg_pose_status_t kg_pose_landmarker_detect(kg_pose_landmarker_t *self, const uint8_t *rgb,
                                           int width, int height, int64_t timestamp_ms,
                                           kg_pose_t *pose, char error[KG_POSE_ERROR_SIZE])
{
    void *image = NULL;
    char *text = NULL;
    mp_pose_result_t result;

    pose->found = pose->has_world = false;
    error[0] = '\0';
    if (timestamp_ms <= self->last_ms) {
        timestamp_ms = self->last_ms + 1;
    }
    self->last_ms = timestamp_ms;

    int status = self->mp.image_create(MP_IMAGE_FORMAT_SRGB, width, height, rgb,
                                       width * height * 3, &image, &text);
    if (status != 0) {
        take_error(&self->mp, "Could not hand the picture to MediaPipe", status, text, error);
        return KG_POSE_FAILED;
    }
    memset(&result, 0, sizeof result);
    status = self->mp.detect_for_video(self->handle, image, NULL, timestamp_ms, &result, &text);
    if (status != 0) {
        take_error(&self->mp, "Pose detection failed", status, text, error);
        self->mp.image_free(image);
        return KG_POSE_FAILED;
    }
    pose->found = copy_landmarks(result.pose_landmarks, result.pose_landmarks_count, pose->image);
    pose->has_world = pose->found
                      && copy_landmarks(result.pose_world_landmarks,
                                        result.pose_world_landmarks_count, pose->world);
    self->mp.close_result(&result);
    self->mp.image_free(image);
    return KG_POSE_OK;
}

void kg_pose_landmarker_destroy(kg_pose_landmarker_t *self)
{
    if (self == NULL) {
        return;
    }
    if (self->handle != NULL) {
        char *text = NULL;
        if (self->mp.close(self->handle, &text) != 0 && text != NULL) {
            self->mp.error_free(text);
        }
    }
    /* The library stays loaded: it may still have threads of its own. */
    free(self);
}
