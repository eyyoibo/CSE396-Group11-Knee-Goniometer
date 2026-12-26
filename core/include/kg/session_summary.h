/**
 * @file session_summary.h
 * @brief Reads a session recording (kg/session_csv.h) back and summarises it.
 *
 * Accepts the files of the desktop program (4 decimals, CR LF), of the mobile
 * app (3 decimals, LF) and of old app versions without the camera columns, and
 * those with a second camera (KG_SESSION_CSV_SECOND_HEADER).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_SESSION_SUMMARY_H
#define KG_SESSION_SUMMARY_H

#include <stddef.h>
#include <stdint.h>

#include "kg/agreement.h"
#include "kg/body.h"
#include "kg/session_csv.h"
#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ----------------------------------------------------------------- reading */

#define KG_SESSION_CSV_COLUMNS 11        /**< KG_SESSION_CSV_HEADER                */
#define KG_SESSION_CSV_ENCODER_COLUMNS 6 /**< Old mobile files: no camera columns  */
#define KG_SESSION_CSV_TWO_CAMERAS 16    /**< KG_SESSION_CSV_SECOND_HEADER as well */

/**
 * @brief Reads one row; a line end is allowed. The four integer columns and the flag
 * must be there, an empty angle, side or visibility means "no value" (NaN).
 *
 * @param columns KG_SESSION_CSV_COLUMNS or KG_SESSION_CSV_ENCODER_COLUMNS.
 * @return KG_OK, KG_ERR_FORMAT for a damaged row (@p out is not changed) or
 *         KG_ERR_ARGUMENT.
 */
kg_status_t kg_session_csv_parse_row(const char *line, size_t length, int columns,
                                     kg_session_row_t *out);

/** Goes through the text of a file; the text must stay in memory. */
typedef struct {
    const char *next;
    const char *end;
    int columns;
    size_t rows;    /**< Rows read so far                                      */
    size_t damaged; /**< Rows skipped, e.g. the cut last line after a crash    */
    kg_session_camera_t second; /**< Second camera of the last row, empty cells if
                                     the file has none                         */
} kg_session_reader_t;

/**
 * @brief Checks the header (a UTF-8 byte order mark may come first).
 * @return KG_OK, or KG_ERR_FORMAT if this is not a session recording.
 */
kg_status_t kg_session_reader_init(kg_session_reader_t *reader, const char *text, size_t length);

/** @brief The next good row; false at the end. Empty lines are ignored. */
bool kg_session_reader_next(kg_session_reader_t *reader, kg_session_row_t *row);

/* ----------------------------------------------------------------- summary */

/** A whole session, one array of @c count values per column. NaN = empty cell. */
typedef struct {
    size_t count;
    const double *timestamp_ms;
    const double *seq;
    const double *left_count;
    const double *right_count;
    const double *left_angle;
    const double *right_angle;
    const double *camera_side; /**< kg_side_t                                  */
    const double *camera_angle;
    const double *camera_ankle;
    const double *visibility;
    const double *valid;       /**< 1 or 0                                     */
    /* The second camera; all NULL if there was none. */
    const double *second_side;
    const double *second_angle;
    const double *second_ankle;
    const double *second_visibility;
    const double *second_valid;
} kg_session_columns_t;

/** Of the finite values; NaN when there is none. */
typedef struct {
    size_t count;
    double min;
    double max;
    double mean;
    double rom; /**< Range of motion, max - min */
} kg_angle_range_t;

typedef struct {
    size_t rows;
    double duration_s;        /**< First to last packet, pauses included       */
    double rate_hz;           /**< Of consecutive packets, so without pauses and
                                   lost packets; NaN if there are none         */
    uint64_t lost;            /**< Missing sequence numbers                    */
    double loss_percent;
    uint64_t restarts;        /**< The ESP32 started again; the time it was
                                   off is unknown and not in the duration      */
    kg_angle_range_t leg[2];  /**< Encoder, by kg_side_t                       */
    kg_side_t camera_side;    /**< The leg with most pairs, KG_SIDE_NONE if none */
    size_t camera_pairs[2];   /**< Rows with a valid camera angle, by leg      */
    kg_agreement_t agreement; /**< Of all pairs, each with its own leg         */
} kg_session_summary_t;

/**
 * @brief Seconds since the first packet for every row. Never decreases; after a
 * restart it goes on from the last value.
 */
void kg_session_time(const kg_session_columns_t *columns, double *seconds);

/** @brief Values that kg_session_pairs() writes to each array: one per row and camera. */
size_t kg_session_pair_count(const kg_session_columns_t *columns);

/**
 * @brief The encoder and camera knee angle of every row, both NaN when the
 * camera had no valid angle. With two cameras all rows of the first one come
 * before those of the second one.
 *
 * The camera value is the latest sample, so at 50 packets and 30 pictures per
 * second some samples are in two rows.
 */
void kg_session_pairs(const kg_session_columns_t *columns, double *encoder, double *camera);

/** @brief Summary; @p encoder and @p camera come from kg_session_pairs(). */
void kg_session_summary(const kg_session_columns_t *columns, const double *encoder,
                        const double *camera, kg_session_summary_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_SESSION_SUMMARY_H */
