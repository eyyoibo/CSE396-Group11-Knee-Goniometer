/**
 * @file camera_policy.h
 * @brief Decides how to hold a webcam's exposure, white balance and focus.
 *
 * Auto-exposure re-adjusts while the subject moves and the landmarks jitter
 * with it, so the automatic controls are turned off at the values they settled
 * on. Drivers do not report these values reliably, so every lock is checked on
 * the camera's own frames and undone if the image or the frame rate changed.
 *
 * Exposure:
 *   1. Let auto-exposure settle and measure the target brightness and FPS.
 *   2. Switch to manual at the exposure the driver reports, measure again.
 *   3. If the brightness is off by more than max(15, 0.15 x target) grey
 *      levels, search the exposure by bisection. Exposures that would lower
 *      the frame rate are not tried.
 *   4. Hold the value for verify_s and measure again, because some drivers
 *      apply it only after several frames. Otherwise go back to automatic.
 *
 * White balance is kept only if the blue / red ratio stays within 10 %.
 *
 * The code has no camera dependency: the caller supplies the driver as
 * function pointers with the meaning of OpenCV's get / set / read.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_CAMERA_POLICY_H
#define KG_CAMERA_POLICY_H

#include <stdbool.h>
#include <stddef.h>

#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Property ids, same values as OpenCV's CAP_PROP_*. */
enum {
    KG_CAM_PROP_EXPOSURE = 15,
    KG_CAM_PROP_AUTO_EXPOSURE = 21,
    KG_CAM_PROP_FOCUS = 28,
    KG_CAM_PROP_AUTOFOCUS = 39,
    KG_CAM_PROP_AUTO_WB = 44,
    KG_CAM_PROP_WB_TEMPERATURE = 45
};

/** CAP_PROP_AUTO_EXPOSURE values of DirectShow and Media Foundation. */
#define KG_CAM_AUTO_EXPOSURE_MANUAL 0.25
#define KG_CAM_AUTO_EXPOSURE_AUTO 0.75
/** Mean grey level below which nothing is locked (lens covered). */
#define KG_CAM_MIN_LOCK_BRIGHTNESS 15.0

/** Mean of each colour channel of one frame, 0 .. 255. */
typedef struct {
    double blue;
    double green;
    double red;
} kg_frame_means_t;

/** The camera, as seen by this module. */
typedef struct {
    void *ctx;
    /** Property value, -1 if the driver does not know the property. */
    double (*get)(void *ctx, int prop);
    /** @return true if the driver accepted the value. */
    bool (*set)(void *ctx, int prop, double value);
    /** Reads one frame; @p means is NULL when the frame is only waited for. */
    bool (*read)(void *ctx, kg_frame_means_t *means);
    /** Monotonic time in seconds. */
    double (*clock)(void *ctx);
} kg_camera_driver_t;

typedef enum {
    KG_CAM_SETTING_LOCK = 0, /**< let it settle, then hold */
    KG_CAM_SETTING_AUTO,     /**< leave the driver alone */
    KG_CAM_SETTING_VALUE     /**< a number in driver units */
} kg_camera_setting_kind_t;

typedef struct {
    kg_camera_setting_kind_t kind;
    double value; /**< used with KG_CAM_SETTING_VALUE */
} kg_camera_setting_t;

typedef struct {
    kg_camera_setting_t exposure;
    kg_camera_setting_t white_balance;
    kg_camera_setting_t focus;
    double settle_s;             /**< time auto controls get before the lock */
    double step_s;               /**< time a new value gets before it is measured */
    int measure_frames;          /**< frames averaged per measurement */
    double verify_s;             /**< the chosen exposure is held this long */
    double min_fps_ratio;        /**< locked FPS must stay above this x auto FPS */
    double brightness_tolerance; /**< relative, at least 15 grey levels */
} kg_camera_settings_t;

typedef enum {
    KG_CAM_MODE_AUTO = 0,
    KG_CAM_MODE_LOCKED,
    KG_CAM_MODE_MANUAL,
    KG_CAM_MODE_UNSUPPORTED,
    KG_CAM_MODE_REJECTED
} kg_camera_mode_t;

#define KG_CAM_DETAIL_SIZE 160

typedef struct {
    kg_camera_mode_t mode;
    bool has_value;
    double value; /**< value in use, driver units */
    char detail[KG_CAM_DETAIL_SIZE];
} kg_camera_result_t;

typedef struct {
    kg_camera_result_t exposure;
    kg_camera_result_t white_balance;
    kg_camera_result_t focus;
    /* Controls kg_camera_restore_auto() has to put back. */
    bool exposure_changed;
    bool white_balance_changed;
    bool focus_changed;
} kg_camera_report_t;

/** Brightness (mean grey level), blue / red ratio and frame rate. */
typedef struct {
    double brightness;
    double blue_red;
    double fps; /**< NaN with fewer than two frames */
} kg_camera_measurement_t;

/** Lock everything, with the timings measured on the team's cameras. */
void kg_camera_settings_default(kg_camera_settings_t *s);

/** @return false if no frame could be read. */
bool kg_camera_measure(const kg_camera_driver_t *cam, int frames, kg_camera_measurement_t *out);

/** Applies the settings to an open camera and checks the result on its frames. */
void kg_camera_apply_controls(const kg_camera_driver_t *cam, const kg_camera_settings_t *s,
                              kg_camera_report_t *report);

/** Turns the controls changed by kg_camera_apply_controls() back to automatic. */
void kg_camera_restore_auto(const kg_camera_driver_t *cam, kg_camera_report_t *report);

/** "auto", "locked", "manual", "unsupported" or "rejected". */
const char *kg_camera_mode_name(kg_camera_mode_t mode);

/**
 * @brief One line such as "exposure locked -11, white balance unsupported, ...".
 * @return Length without the terminator, as snprintf.
 */
int kg_camera_report_summary(const kg_camera_report_t *report, char *out, size_t size);

/**
 * @brief Parses "auto", "lock" (any case) or a number.
 * @return KG_ERR_FORMAT if the text is none of these.
 */
kg_status_t kg_camera_setting_parse(const char *text, kg_camera_setting_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_CAMERA_POLICY_H */
