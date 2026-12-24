/**
 * @file run_log.c
 * @brief CSV and JSON files of a measurement run, see run_log.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L /* localtime_r */
#endif

#include "run_log.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "tool_util.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/utsname.h>
#endif

#define MEDIAPIPE_VERSION "0.10.35" /* download_deps.cmake */

/* -------------------------------------------------------------------- CSV */

static const char *const columns =
    "timestamp_s,frame,side,visibility,angle_raw_deg,angle_filtered_deg,valid,"
    "ankle_raw_deg,ankle_filtered_deg,ankle_valid,"
    "capture_ms,inference_ms,display_ms,fps,hip_visibility,knee_visibility,ankle_visibility,"
    "sharpness,brightness,angle_smoothed_deg";

/* The file is opened in binary mode; CSV lines end with CR LF. */
void kg_csv_header(FILE *f)
{
    (void)fprintf(f, "%s\r\n", columns);
}

static void cell(FILE *f, double value, int decimals)
{
    (void)fputc(',', f);
    if (isfinite(value)) {
        (void)fprintf(f, "%.*f", decimals, value);
    }
}

void kg_csv_row(FILE *f, double t, long frame, const kg_leg_analysis_t *leg, double filtered,
                double ankle_filtered, const kg_frame_timing_t *timing)
{
    static const kg_frame_timing_t unknown = { NAN, NAN, NAN, NAN, NAN, NAN };
    const kg_frame_timing_t *const time = timing != NULL ? timing : &unknown;
    const char *side = "";

    if (leg != NULL) {
        side = leg->side == KG_SIDE_LEFT ? "left" : "right";
    }
    (void)fprintf(f, "%.4f,%ld,%s", t, frame, side);
    cell(f, leg != NULL ? leg->visibility : NAN, 3);
    cell(f, leg != NULL ? leg->angle_deg : NAN, 3);
    cell(f, filtered, 3);
    (void)fprintf(f, ",%d", leg != NULL && leg->valid);
    cell(f, leg != NULL ? leg->ankle_deg : NAN, 3);
    cell(f, ankle_filtered, 3);
    (void)fprintf(f, ",%d", leg != NULL && leg->ankle_valid);
    cell(f, time->capture_ms, 2);
    cell(f, time->inference_ms, 2);
    cell(f, time->display_ms, 2);
    cell(f, time->fps, 2);
    for (int i = KG_LEG_HIP; i <= KG_LEG_ANKLE; i++) {
        cell(f, leg != NULL ? leg->landmark_visibility[i] : NAN, 3);
    }
    cell(f, time->sharpness, 2);
    cell(f, time->brightness, 2);
    cell(f, leg != NULL ? leg->angle_smoothed_deg : NAN, 3);
    (void)fputs("\r\n", f);
}

int kg_load_csv_timestamps(const char *path, double **out, size_t *count)
{
    csv_table table;

    *out = NULL;
    *count = 0;
    if (csv_load(path, &table) != 0) {
        return -1;
    }
    const int column = csv_column(&table, "timestamp_s");
    double *times = tool_alloc(table.rows, sizeof *times);
    for (size_t i = 0; i < table.rows; i++) {
        if (!tool_parse_number(csv_cell(&table, i, column), &times[i])) {
            free(times);
            csv_free(&table);
            return -2;
        }
    }
    *out = times;
    *count = table.rows;
    csv_free(&table);
    return 0;
}

/* ------------------------------------------------------------------- JSON */

void kg_format_number(double value, char *out, size_t size)
{
    char digits[40];
    if (!isfinite(value)) {
        (void)snprintf(out, size, isnan(value) ? "NaN" : value > 0 ? "Infinity" : "-Infinity");
        return;
    }
    int precision = 0;
    do { /* fewest digits that read back as the same value */
        (void)snprintf(digits, sizeof digits, "%.*e", precision, value);
    } while (strtod(digits, NULL) != value && ++precision < 17);

    const int exponent = atoi(strchr(digits, 'e') + 1);
    if (exponent < -4 || exponent >= 16) {
        (void)snprintf(out, size, "%s", digits);
    } else {
        const int decimals = precision > exponent ? precision - exponent : 0;
        (void)snprintf(out, size, "%.*f%s", decimals, value, decimals == 0 ? ".0" : "");
    }
}

/* Code point at *s (UTF-8) and moves on; U+FFFD for a wrong byte. */
static uint32_t next_code_point(const unsigned char **s)
{
    const unsigned char first = *(*s)++;
    const int more = first < 0x80 ? 0 : first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : first >= 0xc0 ? 1 : -1;
    if (more < 0) {
        return 0xfffd;
    }
    uint32_t code = more == 0 ? first : first & (0x3fu >> more);
    for (int i = 0; i < more; i++) {
        if ((**s & 0xc0) != 0x80) {
            return 0xfffd;
        }
        code = code << 6 | (*(*s)++ & 0x3fu);
    }
    return code <= 0x10ffff ? code : 0xfffd;
}

static void json_text(FILE *f, const char *text)
{
    static const char from[] = "\"\\\n\r\t\b\f", to[] = "\"\\nrtbf";
    if (text == NULL) {
        (void)fputs("null", f);
        return;
    }
    (void)fputc('"', f);
    for (const unsigned char *s = (const unsigned char *)text; *s != '\0';) {
        const uint32_t code = next_code_point(&s);
        const char *escaped = code < 0x80 ? strchr(from, (int)code) : NULL;
        if (escaped != NULL) {
            (void)fprintf(f, "\\%c", to[escaped - from]);
        } else if (code >= 0x20 && code < 0x7f) {
            (void)fputc((int)code, f);
        } else if (code < 0x10000) {
            (void)fprintf(f, "\\u%04x", (unsigned)code);
        } else {
            (void)fprintf(f, "\\u%04x\\u%04x", (unsigned)(0xd800 + ((code - 0x10000) >> 10)),
                          (unsigned)(0xdc00 + ((code - 0x10000) & 0x3ff)));
        }
    }
    (void)fputc('"', f);
}

/* "key": with the indentation of @p level; @p first leaves out the comma. */
static void key(FILE *f, int level, bool first, const char *name)
{
    (void)fprintf(f, "%s\n%*s\"%s\": ", first ? "" : ",", 2 * level, "", name);
}

static void text_item(FILE *f, int level, bool first, const char *name, const char *text)
{
    key(f, level, first, name);
    json_text(f, text);
}

static void number_item(FILE *f, int level, bool first, const char *name, double value)
{
    char text[40];
    kg_format_number(value, text, sizeof text);
    key(f, level, first, name);
    (void)fputs(text, f);
}

static void integer_item(FILE *f, int level, bool first, const char *name, long value)
{
    key(f, level, first, name);
    (void)fprintf(f, "%ld", value);
}

static void flag_item(FILE *f, int level, bool first, const char *name, bool value)
{
    key(f, level, first, name);
    (void)fputs(value ? "true" : "false", f);
}

static void open_item(FILE *f, int level, bool first, const char *name)
{
    key(f, level, first, name);
    (void)fputc('{', f);
}

static void close_item(FILE *f, int level)
{
    (void)fprintf(f, "\n%*s}", 2 * level, "");
}

static void control_item(FILE *f, bool first, const char *name, const kg_camera_result_t *r)
{
    open_item(f, 2, first, name);
    text_item(f, 3, true, "mode", kg_camera_mode_name(r->mode));
    if (r->has_value) {
        number_item(f, 3, false, "value", r->value);
    } else {
        text_item(f, 3, false, "value", NULL);
    }
    text_item(f, 3, false, "detail", r->detail);
    close_item(f, 2);
}

/* {"min_cutoff_hz": .., "beta": ..}, or null if the filter is off */
static void filter_item(FILE *f, const char *name, bool on, double min_cutoff, double beta)
{
    if (!on) {
        text_item(f, 2, false, name, NULL);
        return;
    }
    open_item(f, 2, false, name);
    number_item(f, 3, true, "min_cutoff_hz", min_cutoff);
    number_item(f, 3, false, "beta", beta);
    close_item(f, 2);
}

static double round_3(double value)
{
    char text[400];
    (void)snprintf(text, sizeof text, "%.3f", value);
    return strtod(text, NULL);
}

static void platform_name(char *out, size_t size)
{
#ifdef _WIN32
    typedef LONG(WINAPI * version_function)(OSVERSIONINFOW *);
    OSVERSIONINFOW v = { .dwOSVersionInfoSize = sizeof v };
    version_function get = NULL;
    const FARPROC address = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    memcpy(&get, &address, sizeof get);
    if (get != NULL && get(&v) == 0) {
        (void)snprintf(out, size, "Windows-%lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion,
                       v.dwBuildNumber);
    } else {
        (void)snprintf(out, size, "Windows");
    }
#else
    struct utsname u;
    if (uname(&u) == 0) {
        (void)snprintf(out, size, "%s-%s-%s", u.sysname, u.release, u.machine);
    } else {
        (void)snprintf(out, size, "unknown");
    }
#endif
}

/* File name without its folder. */
static const char *base_name(const char *path)
{
    const char *name = path;
    for (const char *c = path; *c != '\0'; c++) {
        if (*c == '/' || *c == '\\') {
            name = c + 1;
        }
    }
    return name;
}

void kg_write_metadata(FILE *f, const kg_run_info_t *info)
{
    static const char *const sides[] = { "auto", "left", "right" };
    const kg_pipeline_options_t *const o = info->options;
    char platform[256];

    (void)fputc('{', f);
    text_item(f, 1, true, "started_at", info->started_at);
    text_item(f, 1, false, "note", o->note);

    open_item(f, 1, false, "source");
    text_item(f, 2, true, "kind", o->video != NULL ? "video" : "camera");
    if (o->video != NULL) {
        text_item(f, 2, false, "camera_index", NULL);
    } else {
        integer_item(f, 2, false, "camera_index", o->camera);
    }
    text_item(f, 2, false, "video_path", o->video);
    text_item(f, 2, false, "timestamps", o->timestamps);
    text_item(f, 2, false, "backend", info->backend);
    text_item(f, 2, false, "backend_requested", o->backend);
    close_item(f, 1);

    open_item(f, 1, false, "camera_controls");
    if (info->controls != NULL) {
        control_item(f, true, "exposure", &info->controls->exposure);
        control_item(f, false, "white_balance", &info->controls->white_balance);
        control_item(f, false, "focus", &info->controls->focus);
        close_item(f, 1);
    } else {
        (void)fputc('}', f);
    }

    open_item(f, 1, false, "requested");
    integer_item(f, 2, true, "width", o->width);
    integer_item(f, 2, false, "height", o->height);
    integer_item(f, 2, false, "fps", o->fps);
    close_item(f, 1);
    open_item(f, 1, false, "actual");
    integer_item(f, 2, true, "width", info->width);
    integer_item(f, 2, false, "height", info->height);
    number_item(f, 2, false, "driver_fps", round_3(info->driver_fps));
    close_item(f, 1);
    text_item(f, 1, false, "model", base_name(info->model_path));

    open_item(f, 1, false, "settings");
    text_item(f, 2, true, "side", sides[o->side + 1]);
    number_item(f, 2, false, "visibility", o->visibility);
    number_item(f, 2, false, "min_detection", o->min_detection);
    number_item(f, 2, false, "min_tracking", o->min_tracking);
    number_item(f, 2, false, "cutoff_hz", o->cutoff);
    integer_item(f, 2, false, "median", o->median);
    filter_item(f, "angle_filter", o->angle_min_cutoff > 0.0, o->angle_min_cutoff, o->angle_beta);
    integer_item(f, 2, false, "rotate", o->rotate);
    filter_item(f, "landmark_smoothing", !o->no_landmark_smoothing, o->landmark_min_cutoff,
                o->landmark_beta);
    flag_item(f, 2, false, "display", !o->no_display);
    flag_item(f, 2, false, "panel", !o->no_display && !o->no_panel);
    text_item(f, 2, false, "record", o->record);
    close_item(f, 1);

    open_item(f, 1, false, "result");
    integer_item(f, 2, true, "frames", info->frames);
    number_item(f, 2, false, "duration_s", round_3(info->duration_s));
    integer_item(f, 2, false, "frames_skipped", info->frames_skipped);
    close_item(f, 1);

    platform_name(platform, sizeof platform);
    open_item(f, 1, false, "versions");
    text_item(f, 2, true, "program", "live_pipeline (C++)");
    text_item(f, 2, false, "opencv", info->opencv_version);
    text_item(f, 2, false, "mediapipe", MEDIAPIPE_VERSION);
    text_item(f, 2, false, "platform", platform);
    close_item(f, 1);
    close_item(f, 0);
}

char *kg_metadata_path(const char *csv_path)
{
    return tool_path_with_suffix(csv_path, ".meta.json");
}

void kg_time_now(char *out, size_t size)
{
    const time_t now = time(NULL);
    struct tm local;
    char offset[8] = "";
#ifdef _WIN32
    (void)localtime_s(&local, &now);
#else
    (void)localtime_r(&now, &local);
#endif
    const size_t n = strftime(out, size, "%Y-%m-%dT%H:%M:%S", &local);
    (void)strftime(offset, sizeof offset, "%z", &local); /* +0300 */
    if (n > 0 && strlen(offset) == 5) {
        (void)snprintf(out + n, size - n, "%.3s:%s", offset, offset + 3);
    }
}
