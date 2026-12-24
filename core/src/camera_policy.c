/**
 * @file camera_policy.c
 * @brief Exposure, white balance and focus decisions, see camera_policy.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/camera_policy.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Exposure search range in the drivers' log2-seconds scale (-6 = 1/64 s). */
#define EXPOSURE_MIN (-13)
#define EXPOSURE_MAX (-1)
#define MIN_BRIGHTNESS_TOLERANCE 15.0
#define MAX_COLOUR_SHIFT 0.10

/* ----------------------------------------------------------------
 * Helpers
 * ---------------------------------------------------------------- */
#if defined(__GNUC__)
__attribute__((format(printf, 5, 6)))
#endif
static void set_result(kg_camera_result_t *r, kg_camera_mode_t mode, bool has_value, double value,
                       const char *format, ...)
{
    va_list args;
    r->mode = mode;
    r->has_value = has_value;
    r->value = has_value ? value : 0.0;
    va_start(args, format);
    (void)vsnprintf(r->detail, sizeof r->detail, format, args);
    va_end(args);
}

/** Drivers return -1 for a property they do not know. */
static bool supported(const kg_camera_driver_t *cam, int prop)
{
    const double value = cam->get(cam->ctx, prop);
    return isfinite(value) && value != -1.0;
}

/** Reads and drops frames, so a new setting takes effect. */
static void wait_frames(const kg_camera_driver_t *cam, double seconds)
{
    const double end = cam->clock(cam->ctx) + seconds;
    while (cam->clock(cam->ctx) < end) {
        (void)cam->read(cam->ctx, NULL);
    }
}

bool kg_camera_measure(const kg_camera_driver_t *cam, int frames, kg_camera_measurement_t *out)
{
    double brightness = 0.0, blue_red = 0.0, first = 0.0, last = 0.0;
    int n = 0;

    /* Three times as many tries: some reads fail right after a change. */
    for (int i = 0; i < frames * 3 && n < frames; i++) {
        kg_frame_means_t m;
        if (!cam->read(cam->ctx, &m)) {
            continue;
        }
        last = cam->clock(cam->ctx);
        if (n == 0) {
            first = last;
        }
        brightness += 0.114 * m.blue + 0.587 * m.green + 0.299 * m.red;
        blue_red += m.blue / fmax(m.red, 1.0);
        n++;
    }
    if (n == 0) {
        return false;
    }
    out->brightness = brightness / n;
    out->blue_red = blue_red / n;
    out->fps = n > 1 && last > first ? (n - 1) / (last - first) : (double)NAN;
    return true;
}

/* ----------------------------------------------------------------
 * Exposure
 * ---------------------------------------------------------------- */
typedef struct {
    const kg_camera_driver_t *cam;
    const kg_camera_settings_t *s;
    const kg_camera_measurement_t *target;
} exposure_search;

static bool try_exposure(const exposure_search *x, double value, kg_camera_measurement_t *m)
{
    (void)x->cam->set(x->cam->ctx, KG_CAM_PROP_EXPOSURE, value);
    wait_frames(x->cam, x->s->step_s);
    return kg_camera_measure(x->cam, x->s->measure_frames, m);
}

/** Brightness within the tolerance and no frame rate lost. */
static bool acceptable(const exposure_search *x, const kg_camera_measurement_t *m)
{
    const double limit = fmax(MIN_BRIGHTNESS_TOLERANCE,
                              x->s->brightness_tolerance * x->target->brightness);
    if (!(fabs(m->brightness - x->target->brightness) <= limit)) {
        return false;
    }
    return !(isfinite(m->fps) && isfinite(x->target->fps) &&
             m->fps < x->s->min_fps_ratio * x->target->fps);
}

/** Holds the value for verify_s; true if the image is still right after it. */
static bool exposure_holds(const exposure_search *x, double value)
{
    kg_camera_measurement_t m;
    (void)x->cam->set(x->cam->ctx, KG_CAM_PROP_EXPOSURE, value);
    wait_frames(x->cam, x->s->verify_s);
    return kg_camera_measure(x->cam, x->s->measure_frames * 2, &m) && acceptable(x, &m);
}

/** Back to auto-exposure, which then needs time to recover. */
static void keep_auto_exposure(const exposure_search *x)
{
    (void)x->cam->set(x->cam->ctx, KG_CAM_PROP_AUTO_EXPOSURE, KG_CAM_AUTO_EXPOSURE_AUTO);
    wait_frames(x->cam, x->s->settle_s);
}

static void lock_exposure(const kg_camera_driver_t *cam, const kg_camera_settings_t *s,
                          const kg_camera_measurement_t *target, kg_camera_result_t *r)
{
    const exposure_search x = { cam, s, target };
    const double reported = cam->get(cam->ctx, KG_CAM_PROP_EXPOSURE);
    kg_camera_measurement_t m, best = { 0.0, 0.0, 0.0 };
    double best_value = 0.0;
    bool have_best = false;

    if (!cam->set(cam->ctx, KG_CAM_PROP_AUTO_EXPOSURE, KG_CAM_AUTO_EXPOSURE_MANUAL)) {
        set_result(r, KG_CAM_MODE_UNSUPPORTED, false, 0.0, "driver refused manual exposure");
        return;
    }
    if (supported(cam, KG_CAM_PROP_EXPOSURE) && try_exposure(&x, reported, &m)) {
        best = m;
        best_value = reported;
        have_best = true;
        if (acceptable(&x, &m) && exposure_holds(&x, reported)) {
            set_result(r, KG_CAM_MODE_LOCKED, true, reported, "value reported by auto-exposure");
            return;
        }
    }

    /* Bisection on the integer scale: brightness grows with the exposure.
     * Exposures longer than one frame at the lowest accepted FPS are skipped. */
    int lo = EXPOSURE_MIN, hi = EXPOSURE_MAX;
    if (isfinite(target->fps) && target->fps > 0.0) {
        const double longest = floor(log2(1.0 / (s->min_fps_ratio * target->fps)));
        if (longest < hi) {
            hi = longest < EXPOSURE_MIN - 1 ? EXPOSURE_MIN - 1 : (int)longest;
        }
    }
    while (lo <= hi) {
        const int mid = (int)floor((lo + hi) / 2.0);
        if (!try_exposure(&x, mid, &m)) {
            break;
        }
        if (!have_best || fabs(m.brightness - target->brightness) <
                              fabs(best.brightness - target->brightness)) {
            best = m;
            best_value = mid;
            have_best = true;
        }
        if (m.brightness < target->brightness) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }

    if (!have_best) {
        keep_auto_exposure(&x);
        set_result(r, KG_CAM_MODE_REJECTED, false, 0.0,
                   "no frames while testing manual exposure; auto-exposure kept");
    } else if (!acceptable(&x, &best)) {
        keep_auto_exposure(&x);
        set_result(r, KG_CAM_MODE_REJECTED, false, 0.0,
                   "best manual value %g gave brightness %.0f vs auto %.0f, %.1f vs %.1f FPS; "
                   "auto-exposure kept",
                   best_value, best.brightness, target->brightness, best.fps, target->fps);
    } else if (exposure_holds(&x, best_value)) {
        set_result(r, KG_CAM_MODE_LOCKED, true, best_value,
                   "found by brightness (%.0f vs auto %.0f)", best.brightness,
                   target->brightness);
    } else {
        if (!kg_camera_measure(cam, s->measure_frames, &m)) {
            m = best;
        }
        keep_auto_exposure(&x);
        set_result(r, KG_CAM_MODE_REJECTED, false, 0.0,
                   "exposure %g did not hold: brightness %.0f vs auto %.0f, %.1f vs %.1f FPS "
                   "after %g s; auto-exposure kept",
                   best_value, m.brightness, target->brightness, m.fps, target->fps,
                   s->verify_s);
    }
}

/* ----------------------------------------------------------------
 * White balance and focus
 * ---------------------------------------------------------------- */
static void lock_white_balance(const kg_camera_driver_t *cam, const kg_camera_settings_t *s,
                               const kg_camera_measurement_t *target, kg_camera_result_t *r)
{
    kg_camera_measurement_t m;

    if (!supported(cam, KG_CAM_PROP_AUTO_WB) || !supported(cam, KG_CAM_PROP_WB_TEMPERATURE)) {
        set_result(r, KG_CAM_MODE_UNSUPPORTED, false, 0.0,
                   "driver has no white balance control");
        return;
    }
    const double reported = cam->get(cam->ctx, KG_CAM_PROP_WB_TEMPERATURE);
    if (!cam->set(cam->ctx, KG_CAM_PROP_AUTO_WB, 0.0)) {
        set_result(r, KG_CAM_MODE_UNSUPPORTED, false, 0.0,
                   "driver refused manual white balance");
        return;
    }
    (void)cam->set(cam->ctx, KG_CAM_PROP_WB_TEMPERATURE, reported);
    wait_frames(cam, s->step_s);
    const bool measured = kg_camera_measure(cam, s->measure_frames, &m);
    if (measured && fabs(m.blue_red / target->blue_red - 1.0) <= MAX_COLOUR_SHIFT) {
        set_result(r, KG_CAM_MODE_LOCKED, true, reported,
                   "value reported by auto white balance");
        return;
    }
    (void)cam->set(cam->ctx, KG_CAM_PROP_AUTO_WB, 1.0);
    if (measured) {
        set_result(r, KG_CAM_MODE_REJECTED, false, 0.0,
                   "colour changed at %g K (blue/red %.2f vs %.2f); auto white balance kept",
                   reported, m.blue_red, target->blue_red);
    } else {
        set_result(r, KG_CAM_MODE_REJECTED, false, 0.0,
                   "colour changed at %g K; auto white balance kept", reported);
    }
}

static void lock_focus(const kg_camera_driver_t *cam, const kg_camera_setting_t *setting,
                       kg_camera_result_t *r)
{
    if (!supported(cam, KG_CAM_PROP_AUTOFOCUS) && !supported(cam, KG_CAM_PROP_FOCUS)) {
        set_result(r, KG_CAM_MODE_UNSUPPORTED, false, 0.0,
                   "fixed-focus camera or focus not exposed");
        return;
    }
    if (!cam->set(cam->ctx, KG_CAM_PROP_AUTOFOCUS, 0.0)) {
        set_result(r, KG_CAM_MODE_UNSUPPORTED, false, 0.0,
                   "driver refused to turn autofocus off");
        return;
    }
    if (setting->kind == KG_CAM_SETTING_VALUE) {
        (void)cam->set(cam->ctx, KG_CAM_PROP_FOCUS, setting->value);
        set_result(r, KG_CAM_MODE_MANUAL, true, cam->get(cam->ctx, KG_CAM_PROP_FOCUS), "%s", "");
    } else {
        set_result(r, KG_CAM_MODE_LOCKED, true, cam->get(cam->ctx, KG_CAM_PROP_FOCUS),
                   "autofocus off at its last position");
    }
}

/** Automatic control off, then the user's number. */
static void set_manual(const kg_camera_driver_t *cam, int auto_prop, double auto_off,
                       int value_prop, double value, const char *refused, kg_camera_result_t *r)
{
    if (cam->set(cam->ctx, auto_prop, auto_off) && cam->set(cam->ctx, value_prop, value)) {
        set_result(r, KG_CAM_MODE_MANUAL, true, value, "%s", "");
    } else {
        set_result(r, KG_CAM_MODE_UNSUPPORTED, false, 0.0, "%s", refused);
    }
}

/* ----------------------------------------------------------------
 * Public functions
 * ---------------------------------------------------------------- */
void kg_camera_settings_default(kg_camera_settings_t *s)
{
    const kg_camera_setting_t lock = { KG_CAM_SETTING_LOCK, 0.0 };
    s->exposure = lock;
    s->white_balance = lock;
    s->focus = lock;
    s->settle_s = 1.5;
    s->step_s = 0.35;
    s->measure_frames = 6;
    s->verify_s = 1.0;
    s->min_fps_ratio = 0.8;
    s->brightness_tolerance = 0.15;
}

static void set_all(kg_camera_report_t *report, kg_camera_mode_t mode, const char *detail)
{
    set_result(&report->exposure, mode, false, 0.0, "%s", detail);
    set_result(&report->white_balance, mode, false, 0.0, "%s", detail);
    set_result(&report->focus, mode, false, 0.0, "%s", detail);
}

static bool in_use(const kg_camera_result_t *r)
{
    return r->mode == KG_CAM_MODE_LOCKED || r->mode == KG_CAM_MODE_MANUAL;
}

void kg_camera_apply_controls(const kg_camera_driver_t *cam, const kg_camera_settings_t *s,
                              kg_camera_report_t *report)
{
    kg_camera_measurement_t target;

    memset(report, 0, sizeof *report);
    set_all(report, KG_CAM_MODE_AUTO, "");
    if (s->exposure.kind == KG_CAM_SETTING_AUTO &&
        s->white_balance.kind == KG_CAM_SETTING_AUTO && s->focus.kind == KG_CAM_SETTING_AUTO) {
        return;
    }

    /* Start from automatic, so the settled values are the camera's own choice. */
    if (s->exposure.kind != KG_CAM_SETTING_AUTO) {
        (void)cam->set(cam->ctx, KG_CAM_PROP_AUTO_EXPOSURE, KG_CAM_AUTO_EXPOSURE_AUTO);
    }
    if (s->white_balance.kind != KG_CAM_SETTING_AUTO && supported(cam, KG_CAM_PROP_AUTO_WB)) {
        (void)cam->set(cam->ctx, KG_CAM_PROP_AUTO_WB, 1.0);
    }
    wait_frames(cam, s->settle_s);
    if (!kg_camera_measure(cam, s->measure_frames * 2, &target)) {
        set_all(report, KG_CAM_MODE_REJECTED, "no frames");
        return;
    }

    /* A lock measured on a black image would be wrong once the camera sees
     * the scene, so automatic control is kept. */
    const bool too_dark = target.brightness < KG_CAM_MIN_LOCK_BRIGHTNESS;
    char dark_reason[KG_CAM_DETAIL_SIZE];
    (void)snprintf(dark_reason, sizeof dark_reason,
                   "image too dark to lock (mean %.0f, lens covered?); automatic kept",
                   target.brightness);

    if (s->exposure.kind == KG_CAM_SETTING_VALUE) {
        set_manual(cam, KG_CAM_PROP_AUTO_EXPOSURE, KG_CAM_AUTO_EXPOSURE_MANUAL,
                   KG_CAM_PROP_EXPOSURE, s->exposure.value, "driver refused manual exposure",
                   &report->exposure);
    } else if (s->exposure.kind == KG_CAM_SETTING_LOCK && too_dark) {
        set_result(&report->exposure, KG_CAM_MODE_REJECTED, false, 0.0, "%s", dark_reason);
    } else if (s->exposure.kind == KG_CAM_SETTING_LOCK) {
        lock_exposure(cam, s, &target, &report->exposure);
    }
    report->exposure_changed = in_use(&report->exposure);

    /* White balance is measured after the exposure is fixed. */
    if (s->white_balance.kind == KG_CAM_SETTING_VALUE) {
        set_manual(cam, KG_CAM_PROP_AUTO_WB, 0.0, KG_CAM_PROP_WB_TEMPERATURE,
                   s->white_balance.value, "driver refused manual white balance",
                   &report->white_balance);
    } else if (s->white_balance.kind == KG_CAM_SETTING_LOCK) {
        if (too_dark && supported(cam, KG_CAM_PROP_AUTO_WB)) {
            set_result(&report->white_balance, KG_CAM_MODE_REJECTED, false, 0.0, "%s",
                       dark_reason);
        } else {
            lock_white_balance(cam, s, &target, &report->white_balance);
        }
    }
    report->white_balance_changed = in_use(&report->white_balance);

    if (s->focus.kind != KG_CAM_SETTING_AUTO) {
        lock_focus(cam, &s->focus, &report->focus);
    }
    report->focus_changed = in_use(&report->focus);
}

void kg_camera_restore_auto(const kg_camera_driver_t *cam, kg_camera_report_t *report)
{
    if (report->exposure_changed) {
        (void)cam->set(cam->ctx, KG_CAM_PROP_AUTO_EXPOSURE, KG_CAM_AUTO_EXPOSURE_AUTO);
    }
    if (report->white_balance_changed) {
        (void)cam->set(cam->ctx, KG_CAM_PROP_AUTO_WB, 1.0);
    }
    if (report->focus_changed) {
        (void)cam->set(cam->ctx, KG_CAM_PROP_AUTOFOCUS, 1.0);
    }
    report->exposure_changed = false;
    report->white_balance_changed = false;
    report->focus_changed = false;
}

const char *kg_camera_mode_name(kg_camera_mode_t mode)
{
    switch (mode) {
    case KG_CAM_MODE_AUTO: return "auto";
    case KG_CAM_MODE_LOCKED: return "locked";
    case KG_CAM_MODE_MANUAL: return "manual";
    case KG_CAM_MODE_UNSUPPORTED: return "unsupported";
    case KG_CAM_MODE_REJECTED: return "rejected";
    }
    return "unknown";
}

int kg_camera_report_summary(const kg_camera_report_t *report, char *out, size_t size)
{
    const kg_camera_result_t *results[] = { &report->exposure, &report->white_balance,
                                          &report->focus };
    static const char *const names[] = { "exposure", "white balance", "focus" };
    int length = 0;

    for (int i = 0; i < 3; i++) {
        const size_t used = (size_t)length < size ? (size_t)length : size;
        char value[32] = "";
        if (results[i]->has_value && in_use(results[i])) {
            (void)snprintf(value, sizeof value, " %g", results[i]->value);
        }
        const int n = snprintf(size > used ? out + used : NULL, size - used, "%s%s %s%s",
                               i ? ", " : "", names[i], kg_camera_mode_name(results[i]->mode),
                               value);
        if (n < 0) {
            return n;
        }
        length += n;
    }
    return length;
}

kg_status_t kg_camera_setting_parse(const char *text, kg_camera_setting_t *out)
{
    char word[64];
    size_t n = 0;

    while (isspace((unsigned char)*text)) {
        text++;
    }
    for (; text[n] != '\0'; n++) {
        if (n + 1 >= sizeof word) {
            return KG_ERR_FORMAT;
        }
        word[n] = (char)tolower((unsigned char)text[n]);
    }
    while (n > 0 && isspace((unsigned char)word[n - 1])) {
        n--;
    }
    word[n] = '\0';

    if (strcmp(word, "auto") == 0 || strcmp(word, "lock") == 0) {
        out->kind = word[0] == 'a' ? KG_CAM_SETTING_AUTO : KG_CAM_SETTING_LOCK;
        out->value = 0.0;
        return KG_OK;
    }
    /* strtod also takes hexadecimal numbers, which are not wanted here. */
    char *end = word;
    const double value = strtod(word, &end);
    if (n == 0 || *end != '\0' || strchr(word, 'x') != NULL) {
        return KG_ERR_FORMAT;
    }
    out->kind = KG_CAM_SETTING_VALUE;
    out->value = value;
    return KG_OK;
}
