/**
 * @file session_csv.h
 * @brief Text of a session recording: file name, header and rows.
 *
 * One row per encoder packet. The camera columns hold the latest camera sample
 * and are empty when there is none. Opening and writing the file, and the line
 * ends (desktop CR LF, mobile LF), are up to the caller.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_SESSION_CSV_H
#define KG_SESSION_CSV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/body.h"
#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KG_SESSION_CSV_HEADER                                                  \
    "timestamp_ms,seq,left_count,right_count,left_angle,right_angle,"          \
    "camera_side,camera_angle,camera_ankle,visibility,valid_flag"

/** Follows the header above if a second camera was chosen for the recording. */
#define KG_SESSION_CSV_SECOND_HEADER                                           \
    ",camera2_side,camera2_angle,camera2_ankle,camera2_visibility,camera2_valid"

/** Enough for every row with plausible angles, with NUL. */
#define KG_SESSION_CSV_ROW_MAX 256

/** Decimals of the encoder angles: the desktop writes 4, the mobile app 3. */
#define KG_SESSION_CSV_DESKTOP_DECIMALS 4

/** NaN or infinity = empty cell. */
typedef struct {
    uint32_t timestamp_ms;
    uint32_t seq;
    int32_t left_count;
    int32_t right_count;
    double left_angle;
    double right_angle;
    kg_side_t camera_side; /**< The leg the camera measured                    */
    double camera_angle;   /**< Knee flexion                                   */
    double camera_ankle;   /**< + dorsiflexion / - plantarflexion              */
    double visibility;
    bool valid;            /**< The camera knee angle is valid                 */
} kg_session_row_t;

/** @brief One row without its line end. */
kg_status_t kg_session_csv_row(const kg_session_row_t *row, int encoder_decimals, char *out,
                               size_t capacity);

/** What a second camera measured, usually the other leg. The same cells as above. */
typedef struct {
    kg_side_t side;
    double angle;
    double ankle;
    double visibility;
    bool valid;
} kg_session_camera_t;

/** @brief The cells of KG_SESSION_CSV_SECOND_HEADER, to be put behind a row. */
kg_status_t kg_session_csv_second(const kg_session_camera_t *camera, char *out, size_t capacity);

/** Local start time of a recording, for its file name. */
typedef struct {
    int year;
    int month; /**< 1 to 12 */
    int day;
    int hour;
    int minute;
    int second;
} kg_session_time_t;

/**
 * @brief session_YYYYMMDD_HHMMSS_<subject>_<task>.csv
 *
 * Characters that Windows does not allow in a file name become "-". The labels
 * are UTF-8.
 */
kg_status_t kg_session_file_name(const kg_session_time_t *start, const char *subject,
                                 const char *task, char *out, size_t capacity);

/** @brief The replacement on its own, for other files named after a session. */
kg_status_t kg_file_label(const char *text, char *out, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif /* KG_SESSION_CSV_H */
