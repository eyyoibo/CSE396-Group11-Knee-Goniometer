/**
 * @file camera_run.c
 * @brief Figures of a camera run, see camera_run.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "camera_run.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "json_reader.h"
#include "tool_util.h"
#ifdef KG_HAVE_OPENCV
#include "video_quality.h"
#endif

#define GAP_FACTOR 1.5            /* a longer interval than this many periods is a gap */
#define NOISE_HALF_WINDOW_S 0.25  /* centred window of the noise reference mean */
#define DRIFT_MIN_FRAMES 5        /* valid frames a second needs to count for the drift */

static const char *const COLUMN_NAMES[COL_COUNT] = {
    "timestamp_s",    "angle_raw_deg",   "angle_smoothed_deg", "angle_filtered_deg",
    "valid",          "capture_ms",      "inference_ms",       "display_ms",
    "fps",            "hip_visibility",  "knee_visibility",    "ankle_visibility",
    "sharpness",      "brightness",
};

/* ----------------------------------------------------------------
 * Loading
 * ---------------------------------------------------------------- */
int camera_run_load(const char *path, camera_run *run)
{
    csv_table table;
    memset(run, 0, sizeof *run);
    if (csv_load(path, &table) != 0) {
        return -1;
    }
    run->frames = table.rows;
    for (int c = 0; c < COL_COUNT; c++) {
        const int column = csv_column(&table, COLUMN_NAMES[c]);
        run->columns[c] = tool_alloc(table.rows, sizeof(double));
        for (size_t row = 0; row < table.rows; row++) {
            if (!tool_parse_number(csv_cell(&table, row, column), &run->columns[c][row])) {
                run->columns[c][row] = NAN;
            }
        }
    }
    csv_free(&table);
    return 0;
}

void camera_run_free(camera_run *run)
{
    for (int c = 0; c < COL_COUNT; c++) {
        free(run->columns[c]);
    }
    memset(run, 0, sizeof *run);
}

void camera_run_select(camera_run *run, double start_s, double end_s)
{
    size_t kept = 0;
    for (size_t i = 0; i < run->frames; i++) {
        const double t = run->columns[COL_TIMESTAMP][i];
        if ((!isnan(start_s) && !(t >= start_s)) || (!isnan(end_s) && !(t <= end_s))) {
            continue;
        }
        for (int c = 0; c < COL_COUNT; c++) {
            run->columns[c][kept] = run->columns[c][i];
        }
        kept++;
    }
    run->frames = kept;
}

#ifdef KG_HAVE_OPENCV
/** The recorded video with the name of the CSV, or NULL; free it. */
static char *find_video(const char *csv_path)
{
    static const char *const suffixes[] = { ".mp4", ".avi", ".mkv" };
    for (int i = 0; i < 3; i++) {
        char *path = tool_path_with_suffix(csv_path, suffixes[i]);
        FILE *f = tool_fopen(path, "rb");
        if (f != NULL) {
            (void)fclose(f);
            return path;
        }
        free(path);
    }
    return NULL;
}
#endif

quality_source camera_run_fill_quality(camera_run *run, const char *csv_path)
{
    for (size_t i = 0; i < run->frames; i++) {
        if (isfinite(run->columns[COL_SHARPNESS][i])) {
            return QUALITY_CSV;
        }
    }
    quality_source source = QUALITY_NONE;
#ifdef KG_HAVE_OPENCV
    char *video = find_video(csv_path);
    if (video != NULL) {
        double *sharp = tool_alloc(run->frames, sizeof *sharp);
        double *bright = tool_alloc(run->frames, sizeof *bright);
        if (video_quality(video, sharp, bright, run->frames) == run->frames) {
            memcpy(run->columns[COL_SHARPNESS], sharp, run->frames * sizeof *sharp);
            memcpy(run->columns[COL_BRIGHTNESS], bright, run->frames * sizeof *bright);
            source = QUALITY_VIDEO;
        }
        free(sharp);
        free(bright);
        free(video);
    }
#else
    (void)csv_path;
#endif
    return source;
}

/* ----------------------------------------------------------------
 * Figures
 * ---------------------------------------------------------------- */
static int compare_doubles(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/** Copy of the finite values; free it. */
static double *finite_values(const double *values, size_t n, size_t *count)
{
    double *out = tool_alloc(n, sizeof *out);
    *count = 0;
    for (size_t i = 0; i < n; i++) {
        if (isfinite(values[i])) {
            out[(*count)++] = values[i];
        }
    }
    return out;
}

static double mean_of(const double *v, size_t n)
{
    double sum = 0.0;
    for (size_t i = 0; i < n; i++) {
        sum += v[i];
    }
    return sum / (double)n;
}

static double std_of(const double *v, size_t n)
{
    const double mean = mean_of(v, n);
    double sum = 0.0;
    for (size_t i = 0; i < n; i++) {
        sum += (v[i] - mean) * (v[i] - mean);
    }
    return sqrt(sum / (double)n);
}

/** Linear interpolation between the closest ranks of sorted values. */
static double percentile(const double *sorted, size_t n, double percent)
{
    const double rank = percent / 100.0 * (double)(n - 1);
    const size_t low = (size_t)rank;
    const double part = rank - (double)low;
    return low + 1 < n ? sorted[low] + (sorted[low + 1] - sorted[low]) * part : sorted[n - 1];
}

column_stats compute_stats(const double *values, size_t n)
{
    column_stats s = { NAN, NAN, NAN, NAN, NAN };
    size_t count;
    double *v = finite_values(values, n, &count);
    if (count > 0) {
        s.mean = mean_of(v, count);
        s.std = std_of(v, count);
        qsort(v, count, sizeof *v, compare_doubles);
        s.p95 = percentile(v, count, 95.0);
        s.min = v[0];
        s.max = v[count - 1];
    }
    free(v);
    return s;
}

rate_stats compute_frame_rate(const double *timestamps, size_t n)
{
    rate_stats r = { NAN, NAN, NAN };
    size_t count;
    double *t = finite_values(timestamps, n, &count);
    if (count >= 2 && t[count - 1] > t[0]) {
        const double span = t[count - 1] - t[0];
        const size_t seconds = (size_t)floor(span); /* the partial last one is left out */
        size_t *bins = tool_alloc(seconds, sizeof *bins);
        r.mean = (double)(count - 1) / span;
        for (size_t i = 0; i < count; i++) {
            const double second = t[i] - t[0];
            if (second >= 0.0 && second < (double)seconds) {
                bins[(size_t)second]++;
            }
        }
        for (size_t i = 0; i < seconds; i++) {
            r.min = fmin(r.min, (double)bins[i]); /* fmin ignores the NaN at the start */
            r.max = fmax(r.max, (double)bins[i]);
        }
        free(bins);
    }
    free(t);
    return r;
}

double compute_processed_ratio(const double *timestamps, size_t n, double nominal_fps)
{
    double ratio = NAN;
    size_t count;
    double *t = finite_values(timestamps, n, &count);
    if (nominal_fps > 0.0 && count >= 2 && t[count - 1] > t[0]) {
        ratio = fmin(1.0, (double)count / ((t[count - 1] - t[0]) * nominal_fps + 1.0));
    }
    free(t);
    return ratio;
}

stall_stats compute_stalls(const double *timestamps, size_t n, double nominal_fps)
{
    stall_stats s = { NAN, 0 };
    size_t count, steps = 0;
    double *t = finite_values(timestamps, n, &count);
    double *dt = tool_alloc(count, sizeof *dt);

    for (size_t i = 1; count >= 3 && i < count; i++) {
        if (t[i] - t[i - 1] > 0.0) {
            dt[steps++] = t[i] - t[i - 1];
        }
    }
    if (steps > 0) {
        qsort(dt, steps, sizeof *dt, compare_doubles);
        const double median = 0.5 * (dt[(steps - 1) / 2] + dt[steps / 2]);
        const double period = nominal_fps > 0.0 ? 1.0 / nominal_fps : median;
        double missing = 0.0;
        for (size_t i = 0; i < steps; i++) {
            if (dt[i] > GAP_FACTOR * period) {
                missing += nearbyint(dt[i] / period) - 1.0;
            }
        }
        s.period_ms = period * 1000.0;
        s.missing = (long)fmax(missing, 0.0);
    }
    free(t);
    free(dt);
    return s;
}

typedef struct {
    size_t n;
    double *t;
    double *angle;
} valid_frames;

static valid_frames select_valid(const double *t, const double *angle, const double *valid,
                                 size_t n)
{
    valid_frames v = { 0, tool_alloc(n, sizeof(double)), tool_alloc(n, sizeof(double)) };
    for (size_t i = 0; i < n; i++) {
        if (valid[i] == 1.0 && isfinite(angle[i]) && isfinite(t[i])) {
            v.t[v.n] = t[i];
            v.angle[v.n++] = angle[i];
        }
    }
    return v;
}

double compute_knee_noise(const double *t, const double *angle, const double *valid, size_t n)
{
    valid_frames v = select_valid(t, angle, valid, n);
    double *sum = tool_alloc(v.n + 1, sizeof *sum); /* sum[i] = angle[0] + ... + angle[i-1] */
    double squares = 0.0;
    size_t used = 0, low = 0, high = 0;

    for (size_t i = 0; i < v.n; i++) {
        sum[i + 1] = sum[i] + v.angle[i];
    }
    for (size_t i = 0; v.n >= 3 && i < v.n; i++) {
        while (low < v.n && v.t[low] < v.t[i] - NOISE_HALF_WINDOW_S) {
            low++;
        }
        while (high < v.n && v.t[high] <= v.t[i] + NOISE_HALF_WINDOW_S) {
            high++;
        }
        if (high - low >= 3) {
            const double local = (sum[high] - sum[low]) / (double)(high - low);
            squares += (v.angle[i] - local) * (v.angle[i] - local);
            used++;
        }
    }
    free(sum);
    free(v.t);
    free(v.angle);
    return used > 0 ? sqrt(squares / (double)used) : NAN;
}

double compute_knee_drift(const double *t, const double *angle, const double *valid, size_t n)
{
    valid_frames v = select_valid(t, angle, valid, n);
    double low = NAN, high = NAN;
    int seconds = 0;

    for (size_t i = 0; i < v.n;) { /* timestamps increase: one second is one block */
        const double second = trunc(v.t[i] - v.t[0]);
        size_t end = i;
        while (end < v.n && trunc(v.t[end] - v.t[0]) == second) {
            end++;
        }
        if (end - i >= DRIFT_MIN_FRAMES) {
            const double mean = mean_of(v.angle + i, end - i);
            low = fmin(low, mean);
            high = fmax(high, mean);
            seconds++;
        }
        i = end;
    }
    free(v.t);
    free(v.angle);
    return seconds >= 2 ? high - low : NAN;
}

spread_stats compute_knee_spread(const double *angle, const double *valid, size_t n)
{
    spread_stats s = { NAN, NAN };
    double *a = tool_alloc(n, sizeof *a), squares = 0.0;
    size_t count = 0, steps = 0;
    bool previous = false;

    for (size_t i = 0; i < n; i++) {
        const bool ok = valid[i] == 1.0 && isfinite(angle[i]);
        if (ok) {
            a[count++] = angle[i];
        }
        if (ok && previous) {
            squares += (angle[i] - angle[i - 1]) * (angle[i] - angle[i - 1]);
            steps++;
        }
        previous = ok;
    }
    if (count >= 2) {
        s.std = std_of(a, count);
        s.step_rms = steps > 0 ? sqrt(squares / (double)steps) : NAN;
    }
    free(a);
    return s;
}

/* ----------------------------------------------------------------
 * Run info
 * ---------------------------------------------------------------- */
/** The value the way the reports print it; free it. */
static char *value_text(const char *json, const char *path, const char *if_missing)
{
    static const char *const words[] = { "", "None", "False", "True" };
    json_value v = json_get(json, path);
    const char *text = v.type == JSON_MISSING ? if_missing
                       : v.text != NULL       ? v.text
                       : v.type <= JSON_TRUE  ? words[v.type]
                                              : "";
    char *copy = tool_alloc(strlen(text) + 1, 1);
    memcpy(copy, text, strlen(text));
    json_free(&v);
    return copy;
}

/** The string at @p path, or "" for anything else; free it. */
static char *string_or_empty(const char *json, const char *path)
{
    json_value v = json_get(json, path);
    const bool is_string = v.type == JSON_STRING;
    json_free(&v);
    return is_string ? value_text(json, path, "") : tool_alloc(1, 1);
}

static void remove_all(char *text, const char *part)
{
    for (char *p = strstr(text, part); p != NULL; p = strstr(p, part)) {
        memmove(p, p + strlen(part), strlen(p + strlen(part)) + 1);
    }
}

/** "cam 0 / MSMF, 1280x720, full"; free it. */
static char *setup_text(const char *json)
{
    char *kind = string_or_empty(json, "source.kind");
    char *index = value_text(json, "source.camera_index", "?");
    char *backend = string_or_empty(json, "source.backend");
    char *width = value_text(json, "actual.width", "?");
    char *height = value_text(json, "actual.height", "?");
    char *model = value_text(json, "model", "");
    const bool camera = strcmp(kind, "camera") == 0;

    remove_all(model, "pose_landmarker_");
    remove_all(model, ".task");
    const size_t size = strlen(index) + strlen(backend) + strlen(width) + strlen(height) +
                        strlen(model) + 32;
    char *text = tool_alloc(size, 1);
    (void)snprintf(text, size, "%s%s%s%s, %sx%s%s%s", camera ? "cam " : "video",
                   camera ? index : "", *backend ? " / " : "", backend, width, height,
                   *model ? ", " : "", model);
    free(kind);
    free(index);
    free(backend);
    free(width);
    free(height);
    free(model);
    return text;
}

/** Text of "<name>.meta.json" next to the CSV, "{}" if missing or invalid; free it. */
static char *load_metadata(const char *csv_path)
{
    char *path = tool_path_with_suffix(csv_path, ".meta.json");
    char *json = tool_read_file(path, NULL);
    free(path);
    if (json == NULL || !json_is_object(json)) {
        free(json);
        json = tool_alloc(3, 1);
        memcpy(json, "{}", 2);
    }
    return json;
}

run_report camera_run_analyze(const camera_run *run, const char *csv_path,
                              quality_source quality, const char *angle)
{
    const size_t n = run->frames;
    double *const *c = run->columns;
    const double *t = c[COL_TIMESTAMP], *valid = c[COL_VALID];
    const double *a = c[strcmp(angle, "smoothed") == 0   ? COL_ANGLE_SMOOTHED
                        : strcmp(angle, "filtered") == 0 ? COL_ANGLE_FILTERED
                                                         : COL_ANGLE_RAW];
    char *json = load_metadata(csv_path);
    json_value driver = json_get(json, "actual.driver_fps");
    const double driver_fps = driver.type == JSON_NUMBER ? driver.number : NAN;
    size_t finite, valid_count = 0;
    double *finite_t = finite_values(t, n, &finite);
    run_report r;

    memset(&r, 0, sizeof r);
    for (size_t i = 0; i < n; i++) {
        valid_count += valid[i] == 1.0;
    }
    r.name = tool_path_stem(csv_path);
    r.setup = json[strspn(json, "{ \t\r\n")] == '}' ? tool_alloc(1, 1) : setup_text(json);
    r.note = string_or_empty(json, "note");
    r.angle = angle;
    r.frames = n;
    r.duration_s = finite > 1 ? finite_t[finite - 1] - finite_t[0] : 0.0;
    r.fps = compute_frame_rate(t, n);
    r.processed_ratio = compute_processed_ratio(t, n, driver_fps);
    r.stalls = compute_stalls(t, n, driver_fps);
    r.capture = compute_stats(c[COL_CAPTURE], n);
    r.inference = compute_stats(c[COL_INFERENCE], n);
    r.display = compute_stats(c[COL_DISPLAY], n);
    r.valid_ratio = n > 0 ? (double)valid_count / (double)n : NAN;
    r.noise_deg = compute_knee_noise(t, a, valid, n);
    r.drift_deg = compute_knee_drift(t, a, valid, n);
    r.spread = compute_knee_spread(a, valid, n);
    r.sharpness = compute_stats(c[COL_SHARPNESS], n);
    r.brightness = compute_stats(c[COL_BRIGHTNESS], n);
    r.quality = isfinite(r.sharpness.mean) ? quality : QUALITY_NONE;
    for (int i = 0; i < 3; i++) {
        r.visibility[i] = compute_stats(c[COL_HIP_VISIBILITY + i], n);
    }
    json_free(&driver);
    free(json);
    free(finite_t);
    return r;
}

void run_report_free(run_report *report)
{
    free(report->name);
    free(report->setup);
    free(report->note);
    memset(report, 0, sizeof *report);
}

/* ----------------------------------------------------------------
 * Output
 * ---------------------------------------------------------------- */
typedef struct {
    char text[48];
} number_text;

/** The number, or "-" without data. */
static number_text num(double value, int decimals)
{
    number_text n = { "-" };
    if (isfinite(value)) {
        (void)snprintf(n.text, sizeof n.text, "%.*f", decimals, value);
    }
    return n;
}

/** Coefficient of variation in percent. */
static double cv_percent(const column_stats *s)
{
    return isfinite(s->mean) && s->mean > 0.0 ? 100.0 * s->std / s->mean : NAN;
}

static void print_timing(FILE *out, const char *label, const column_stats *s)
{
    (void)fprintf(out, "%-11s mean %s ms  p95 %s ms  max %s ms\n", label, num(s->mean, 1).text,
                  num(s->p95, 1).text, num(s->max, 1).text);
}

void print_run_report(const run_report *r, FILE *out)
{
    static const char *const joints[] = { "hip", "knee", "ankle" };

    (void)fprintf(out, "== %s ==\n", r->name);
    if (*r->setup) {
        (void)fprintf(out, "Setup:      %s\n", r->setup);
    }
    if (*r->note) {
        (void)fprintf(out, "Note:       %s\n", r->note);
    }
    (void)fprintf(out, "Frames:     %zu in %.1f s\n", r->frames, r->duration_s);
    (void)fprintf(out, "FPS:        mean %s  (slowest second %s, fastest %s)\n",
                  num(r->fps.mean, 1).text, num(r->fps.min, 0).text, num(r->fps.max, 0).text);
    (void)fprintf(out, "Processed:  %s %% of the camera's frames\n",
                  num(r->processed_ratio * 100.0, 0).text);
    (void)fprintf(out, "Stalls:     %ld frames lost in gaps > %.1f x %s ms\n",
                  r->stalls.missing, GAP_FACTOR, num(r->stalls.period_ms, 1).text);
    print_timing(out, "Capture:", &r->capture);
    print_timing(out, "Inference:", &r->inference);
    print_timing(out, "Display:", &r->display);
    (void)fprintf(out, "Valid:      %s %% of frames\n", num(r->valid_ratio * 100.0, 0).text);
    (void)fprintf(out,
                  "Knee angle (%s): noise %s deg  drift %s deg (still runs only)  std %s deg  "
                  "frame-to-frame RMS %s deg\n",
                  r->angle, num(r->noise_deg, 2).text, num(r->drift_deg, 1).text,
                  num(r->spread.std, 2).text, num(r->spread.step_rms, 2).text);
    if (r->quality != QUALITY_NONE) {
        (void)fprintf(out, "Image:      sharpness %s (CV %s %%, min %s)  brightness %s-%s%s\n",
                      num(r->sharpness.mean, 0).text, num(cv_percent(&r->sharpness), 0).text,
                      num(r->sharpness.min, 0).text, num(r->brightness.min, 0).text,
                      num(r->brightness.max, 0).text,
                      r->quality == QUALITY_VIDEO ? " (from the compressed video)" : "");
    } else {
        (void)fputs("Image:      no sharpness / brightness data\n", out);
    }
    (void)fputs("Visibility: ", out);
    for (int i = 0; i < 3; i++) {
        (void)fprintf(out, "%s%s %s (min %s)", i > 0 ? "  " : "", joints[i],
                      num(r->visibility[i].mean, 2).text, num(r->visibility[i].min, 2).text);
    }
    (void)fputc('\n', out);
}

void print_markdown_header(FILE *out)
{
    (void)fputs("| Run | Setup | FPS mean (min-max) | Processed % | Inference ms mean / p95 "
                "| Display ms mean | Valid % | Knee noise (deg) | Knee drift (deg) "
                "| Sharpness CV % | Brightness range |\n"
                "|---|---|---|---|---|---|---|---|---|---|---|\n",
                out);
}

void print_markdown_row(const run_report *r, FILE *out)
{
    (void)fprintf(out, "| %s | %s | %s (%s-%s) | %s | %s / %s | %s | %s | %s | %s | %s | %s-%s |\n",
                  r->name, *r->setup ? r->setup : "-", num(r->fps.mean, 1).text,
                  num(r->fps.min, 0).text, num(r->fps.max, 0).text,
                  num(r->processed_ratio * 100.0, 0).text, num(r->inference.mean, 1).text,
                  num(r->inference.p95, 1).text, num(r->display.mean, 1).text,
                  num(r->valid_ratio * 100.0, 0).text, num(r->noise_deg, 2).text,
                  num(r->drift_deg, 1).text, num(cv_percent(&r->sharpness), 0).text,
                  num(r->brightness.min, 0).text, num(r->brightness.max, 0).text);
}

/* ----------------------------------------------------------------
 * Command line
 * ---------------------------------------------------------------- */
static const char USAGE[] =
    "usage: analyze_camera_run [-h] [--from START] [--to END]\n"
    "                          [--angle {raw,smoothed,filtered}] [--markdown]\n"
    "                          csv [csv ...]\n";

static const char HELP[] =
    "\n"
    "Camera run analysis for Module 3: frame rate, loop timing, angle noise and\n"
    "image quality from the CSV the live pipeline writes with --csv and the\n"
    "<name>.meta.json next to it.\n"
    "\n"
    "  Processed  share of the camera's frames the loop processed\n"
    "  Stalls     frames missing in gaps longer than 1.5 frame periods\n"
    "  noise      RMS of the angle around its mean over +/- 0.25 s\n"
    "  drift      range of the one-second means; only meaningful standing still\n"
    "\n"
    "  csv            CSV file(s) written by the live pipeline\n"
    "  --from START   ignore frames before this time in s (default 1.0: model loading)\n"
    "  --to END       ignore frames after this time (s)\n"
    "  --angle NAME   knee angle column for noise and drift: raw (default), smoothed\n"
    "                 or filtered\n"
    "  --markdown     print a README table (one row per run) instead of the report\n";

typedef struct {
    const char **paths;
    int path_count;
    double start_s;
    double end_s;
    const char *angle;
    bool markdown;
} options;

static int usage_error(FILE *err, const char *problem, const char *text)
{
    (void)fprintf(err, "%sanalyze_camera_run: error: %s: '%s'\n", USAGE, problem, text);
    return 2;
}

/** @return -1 to go on, otherwise the exit code. */
static int parse_options(int argc, char **argv, options *o, FILE *out, FILE *err)
{
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            (void)fprintf(out, "%s%s", USAGE, HELP);
            return 0;
        }
        if (strcmp(arg, "--markdown") == 0) {
            o->markdown = true;
        } else if (tool_is_option(arg, "--from") || tool_is_option(arg, "--to")) {
            double *target = tool_is_option(arg, "--from") ? &o->start_s : &o->end_s;
            const char *value = tool_option_value(argc, argv, &i);
            if (!tool_parse_number(value, target)) {
                return usage_error(err, "invalid number", value ? value : "");
            }
        } else if (tool_is_option(arg, "--angle")) {
            const char *value = tool_option_value(argc, argv, &i);
            if (value == NULL || (strcmp(value, "raw") != 0 && strcmp(value, "smoothed") != 0 &&
                                  strcmp(value, "filtered") != 0)) {
                return usage_error(err, "argument --angle: invalid choice", value ? value : "");
            }
            o->angle = value;
        } else if (arg[0] == '-' && arg[1] != '\0') {
            return usage_error(err, "unrecognized argument", arg);
        } else {
            o->paths[o->path_count++] = arg;
        }
    }
    return o->path_count > 0 ? -1 : usage_error(err, "the following argument is required", "csv");
}

int camera_run_main(int argc, char **argv, FILE *out, FILE *err)
{
    options o = { NULL, 0, 1.0, NAN, "raw", false };
    o.paths = tool_alloc((size_t)argc + 1, sizeof *o.paths);
    int code = parse_options(argc, argv, &o, out, err), done = 0;
    run_report *reports = tool_alloc((size_t)o.path_count, sizeof *reports);

    if (code < 0) {
        code = 0;
        for (; code == 0 && done < o.path_count; done += code == 0) {
            camera_run run;
            if (camera_run_load(o.paths[done], &run) != 0) {
                (void)fprintf(err, "cannot read %s\n", o.paths[done]);
                code = 1;
                continue;
            }
            const quality_source quality = camera_run_fill_quality(&run, o.paths[done]);
            camera_run_select(&run, o.start_s, o.end_s);
            if (run.frames == 0) {
                (void)fprintf(err, "%s: no frames in the selected time window.\n",
                              o.paths[done]);
                code = 1;
            } else {
                reports[done] = camera_run_analyze(&run, o.paths[done], quality, o.angle);
            }
            camera_run_free(&run);
        }
        if (code == 0 && o.markdown) {
            print_markdown_header(out);
        }
        for (int i = 0; code == 0 && i < done; i++) {
            if (o.markdown) {
                print_markdown_row(&reports[i], out);
            } else {
                (void)fputs(i > 0 ? "\n" : "", out);
                print_run_report(&reports[i], out);
            }
        }
    }
    for (int i = 0; i < done; i++) {
        run_report_free(&reports[i]);
    }
    free(reports);
    free(o.paths);
    return code;
}
