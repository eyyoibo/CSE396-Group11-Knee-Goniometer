/**
 * @file camera_run.h
 * @brief Camera run analysis: frame rate, loop timing, angle noise and image
 * quality from the per-frame CSV of the live pipeline.
 *
 * Figures without data are NaN.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_CAMERA_RUN_H
#define KG_CAMERA_RUN_H

#include <stddef.h>
#include <stdio.h>

typedef enum {
    COL_TIMESTAMP,
    COL_ANGLE_RAW, /**< unfiltered landmarks, what the encoder comparison uses */
    COL_ANGLE_SMOOTHED, /**< after the landmark filter */
    COL_ANGLE_FILTERED, /**< the displayed angle, after the display filter as well */
    COL_VALID,
    COL_CAPTURE,
    COL_INFERENCE,
    COL_DISPLAY,
    COL_FPS,
    COL_HIP_VISIBILITY,
    COL_KNEE_VISIBILITY,
    COL_ANKLE_VISIBILITY,
    COL_SHARPNESS,
    COL_BRIGHTNESS,
    COL_COUNT
} run_column;

typedef struct {
    size_t frames;
    double *columns[COL_COUNT]; /**< NaN for an empty cell or a missing column */
} camera_run;

/** @return 0, or -1 if the file cannot be read. */
int camera_run_load(const char *path, camera_run *run);
void camera_run_free(camera_run *run);

/** Keeps the rows with start_s <= timestamp <= end_s; NaN = open end. */
void camera_run_select(camera_run *run, double start_s, double end_s);

typedef enum { QUALITY_NONE, QUALITY_CSV, QUALITY_VIDEO } quality_source;

/**
 * @brief Fills the image quality columns of an older CSV from the video with
 * the same name. The recorder writes one frame per CSV row.
 * @return Where the values come from; NONE without a video, with a different
 *         number of frames or in a build without OpenCV.
 */
quality_source camera_run_fill_quality(camera_run *run, const char *csv_path);

typedef struct {
    double mean, p95, min, max, std;
} column_stats;

column_stats compute_stats(const double *values, size_t n);

typedef struct {
    double mean, min, max;
} rate_stats;

/** Mean FPS and the frame count of the slowest and fastest whole second. */
rate_stats compute_frame_rate(const double *t, size_t n);

/** N / (span * nominal_fps + 1), at most 1; NaN if nominal_fps is NaN or <= 0. */
double compute_processed_ratio(const double *t, size_t n, double nominal_fps);

typedef struct {
    double period_ms;
    long missing;
} stall_stats;

/** Frames lost in gaps over 1.5 periods; without nominal_fps the median period. */
stall_stats compute_stalls(const double *t, size_t n, double nominal_fps);

/** RMS of the valid angle around its mean over +/- 0.25 s. */
double compute_knee_noise(const double *t, const double *angle, const double *valid, size_t n);

/** Range of the one-second means with at least 5 valid frames. */
double compute_knee_drift(const double *t, const double *angle, const double *valid, size_t n);

typedef struct {
    double std, step_rms;
} spread_stats;

/** Standard deviation and RMS of the change between consecutive frames. */
spread_stats compute_knee_spread(const double *angle, const double *valid, size_t n);

/** All figures of one run. */
typedef struct {
    char *name;
    char *setup; /**< e.g. "cam 0 / MSMF, 1280x720, full", or "" */
    char *note;  /**< or "" */
    const char *angle; /**< "raw", "smoothed" or "filtered" */
    size_t frames;
    double duration_s;
    rate_stats fps;
    double processed_ratio;
    stall_stats stalls;
    column_stats capture, inference, display;
    double valid_ratio;
    double noise_deg, drift_deg;
    spread_stats spread;
    column_stats sharpness, brightness;
    quality_source quality;
    column_stats visibility[3]; /**< hip, knee, ankle */
} run_report;

/**
 * @brief Computes every figure of an already windowed run.
 * @param csv_path Gives the name of the run and the "<name>.meta.json" next to it.
 * @param angle "raw", "smoothed" or "filtered".
 */
run_report camera_run_analyze(const camera_run *run, const char *csv_path,
                              quality_source quality, const char *angle);
void run_report_free(run_report *report);

void print_run_report(const run_report *r, FILE *out);
void print_markdown_header(FILE *out);
void print_markdown_row(const run_report *r, FILE *out);

/** The command line tool; returns the exit code. */
int camera_run_main(int argc, char **argv, FILE *out, FILE *err);

#endif /* KG_CAMERA_RUN_H */
