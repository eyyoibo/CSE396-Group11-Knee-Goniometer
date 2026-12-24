/**
 * @file pipeline_options.h
 * @brief Command line of the live pipeline.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_PIPELINE_OPTIONS_H
#define KG_PIPELINE_OPTIONS_H

#include <stdbool.h>
#include <stdio.h>

#include "display_smoother.h"
#include "kg/camera_policy.h"
#include "kg/visibility.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Texts are UTF-8 and point into argv; NULL = option not given. */
typedef struct {
    int camera;
    const char *video;
    kg_side_t side; /**< KG_SIDE_NONE = auto */
    const char *csv;
    const char *model;
    int width, height, fps;
    double visibility;
    double min_detection, min_tracking;
    double landmark_min_cutoff, landmark_beta;
    bool no_landmark_smoothing;
    double angle_min_cutoff, angle_beta;
    double cutoff;
    int median;
    bool no_display, no_panel;
    const char *record;
    const char *backend; /**< "auto", "msmf" or "dshow" */
    kg_camera_setting_t exposure, white_balance, focus;
    int rotate;
    double duration; /**< 0 = no limit */
    bool no_capture_thread;
    const char *timestamps;
    const char *note; /**< Never NULL */
} kg_pipeline_options_t;

void kg_pipeline_options_default(kg_pipeline_options_t *options);

/**
 * @brief Reads the command line.
 * @return -1 to go on, otherwise the exit code: 0 after --help, 2 after an
 *         error, whose message has been written to @p err.
 */
int kg_pipeline_options_parse(kg_pipeline_options_t *options, int argc, char **argv, FILE *out,
                              FILE *err);

/** Smoothing of the displayed angles as the options ask for it. */
kg_smoothing_t kg_pipeline_smoothing(const kg_pipeline_options_t *options);

#ifdef __cplusplus
}
#endif

#endif /* KG_PIPELINE_OPTIONS_H */
