/**
 * @file run_log.h
 * @brief Files of a measurement run: the CSV with one row per frame and
 * <name>.meta.json with the camera, the settings and the result.
 *
 * tools/analyze_camera_run reads both.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_RUN_LOG_H
#define KG_RUN_LOG_H

#include <stddef.h>
#include <stdio.h>

#include "kg/camera_policy.h"
#include "leg_analysis.h"
#include "pipeline_options.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Where one round of the loop spent its time, and the picture. NaN = unknown. */
typedef struct {
    double capture_ms;   /**< Waiting for the camera frame */
    double inference_ms; /**< Pose detection with the colour conversion */
    double display_ms;   /**< Overlay, side panel and window */
    double fps;
    double sharpness;    /**< Variance of the Laplacian */
    double brightness;   /**< Mean grey level, 0 .. 255 */
} kg_frame_timing_t;

void kg_csv_header(FILE *f);

/**
 * @brief Writes one row; missing values stay empty.
 *
 * angle_raw_deg is the unsmoothed angle, which the comparison with the encoder
 * has to use.
 *
 * @param leg    NULL if nobody was found.
 * @param timing NULL if it was not measured.
 */
void kg_csv_row(FILE *f, double t, long frame, const kg_leg_analysis_t *leg, double filtered,
                double ankle_filtered, const kg_frame_timing_t *timing);

/**
 * @brief Reads the timestamp_s column of a run CSV.
 * @param out Receives the times, to be freed; NULL on failure.
 * @return 0, -1 if the file cannot be read, -2 if a time is missing or invalid.
 */
int kg_load_csv_timestamps(const char *path, double **out, size_t *count);

/** "run01.csv" -> "run01.meta.json" in the same folder. Free it. */
char *kg_metadata_path(const char *csv_path);

typedef struct {
    const kg_pipeline_options_t *options;
    const char *started_at; /**< ISO 8601 with the UTC offset, see kg_time_now() */
    const char *backend;    /**< Backend that opened the source */
    int width, height;      /**< Accepted by the driver */
    double driver_fps;
    const kg_camera_report_t *controls; /**< NULL if none were applied */
    const char *model_path;
    long frames;
    double duration_s;
    long frames_skipped; /**< Camera frames the loop was too slow for */
    const char *opencv_version;
} kg_run_info_t;

/** Writes everything needed to repeat a run or to compare two of them. */
void kg_write_metadata(FILE *f, const kg_run_info_t *info);

/** Local time as "2026-12-15T10:00:00+03:00". */
void kg_time_now(char *out, size_t size);

/** Shortest text that reads back as the same number, as in Python's JSON. */
void kg_format_number(double value, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* KG_RUN_LOG_H */
