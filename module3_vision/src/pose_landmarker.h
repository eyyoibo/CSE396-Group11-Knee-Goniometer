/**
 * @file pose_landmarker.h
 * @brief MediaPipe Pose Landmarker: one RGB picture in, 33 landmarks out.
 *
 * The MediaPipe library is loaded when the first landmarker is created, so
 * programs start (and the tests run) without it. Pictures are processed in
 * video mode, which tracks the person from frame to frame.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_POSE_LANDMARKER_H
#define KG_POSE_LANDMARKER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/visibility.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KG_DEFAULT_MODEL "pose_landmarker_full.task"
#define KG_POSE_ERROR_SIZE 1024

typedef struct kg_pose_landmarker kg_pose_landmarker_t;

typedef struct {
    const char *model_path; /**< UTF-8; NULL or "" = the downloaded default model */
    double min_detection;   /**< Confidence to find a person, 0 .. 1  */
    double min_tracking;    /**< Confidence to keep following it      */
} kg_pose_options_t;

/** Result for one picture. */
typedef struct {
    bool found;     /**< A person is in the picture                    */
    bool has_world; /**< world is filled; never true without found     */
    kg_landmark_t image[KG_LANDMARK_COUNT]; /**< Fractions of the picture size */
    kg_landmark_t world[KG_LANDMARK_COUNT]; /**< Metres from the hip centre    */
} kg_pose_t;

typedef enum {
    KG_POSE_OK = 0,
    KG_POSE_NO_MODEL,   /**< The model file does not exist            */
    KG_POSE_NO_LIBRARY, /**< The MediaPipe library cannot be loaded   */
    KG_POSE_FAILED      /**< MediaPipe refused the model or a picture */
} kg_pose_status_t;

/**
 * @brief Path of the model that @p options selects.
 * @return true if the file exists.
 */
bool kg_pose_model_path(const kg_pose_options_t *options, char *out, size_t size);

/**
 * @brief Loads the library and the model; takes about a second.
 * @param out   Receives the landmarker, to be given to kg_pose_landmarker_destroy().
 * @param error Receives a message for the user if the result is not KG_POSE_OK.
 */
kg_pose_status_t kg_pose_landmarker_create(const kg_pose_options_t *options,
                                           kg_pose_landmarker_t **out,
                                           char error[KG_POSE_ERROR_SIZE]);

/**
 * @brief Looks for a person in one picture.
 *
 * @param rgb          width * height * 3 bytes without padding.
 * @param timestamp_ms Time of the picture. MediaPipe wants it to grow from
 *                     picture to picture; a value that does not is replaced by
 *                     the last one + 1 ms.
 */
kg_pose_status_t kg_pose_landmarker_detect(kg_pose_landmarker_t *landmarker, const uint8_t *rgb,
                                           int width, int height, int64_t timestamp_ms,
                                           kg_pose_t *pose, char error[KG_POSE_ERROR_SIZE]);

/** Frees the landmarker; NULL is allowed. */
void kg_pose_landmarker_destroy(kg_pose_landmarker_t *landmarker);

#ifdef __cplusplus
}
#endif

#endif /* KG_POSE_LANDMARKER_H */
