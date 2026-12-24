/**
 * @file static_holds.c
 * @brief Static-hold accuracy analysis, see static_holds.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "static_holds.h"

#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "tool_util.h"

#define WINDOW_S 1.0     /* rolling standard deviation */
#define TRIM_S 0.5       /* cut from both ends of a hold */
#define MERGE_GAP_S 0.5  /* e.g. dropped frames inside a hold */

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

typedef struct {
    size_t first;
    size_t last;
} segment;

/** Averages the middle of a segment; false if it is too short to be a hold. */
static bool measure_hold(const double *t, const double *angle, size_t n, segment s,
                         double min_hold_s, static_hold *hold)
{
    const double from = t[s.first] + TRIM_S, to = t[s.last] - TRIM_S;
    if (t[s.last] - t[s.first] < min_hold_s) {
        return false;
    }
    size_t a = 0, b = n; /* timestamps increase: the middle is one block */
    while (a < n && !(t[a] >= from)) {
        a++;
    }
    while (b > a && !(t[b - 1] <= to)) {
        b--;
    }
    if (b - a < 3) {
        return false;
    }
    hold->start_s = t[s.first];
    hold->end_s = t[s.last];
    hold->mean_deg = mean_of(angle + a, b - a);
    hold->std_deg = std_of(angle + a, b - a);
    hold->frames = b - a;
    return true;
}

size_t find_static_holds(const double *t, const double *angle, size_t n, double max_std,
                         double min_hold_s, static_hold *holds)
{
    if (n < 3) {
        return 0;
    }
    bool *still = tool_alloc(n, sizeof *still);
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        while (t[i] - t[j] > WINDOW_S) {
            j++;
        }
        if (t[i] - t[j] >= 0.5 * WINDOW_S && std_of(angle + j, i - j + 1) < max_std) {
            for (size_t k = j; k <= i; k++) {
                still[k] = true;
            }
        }
    }

    /* Contiguous still segments, joined over short gaps at the same angle. */
    segment *segments = tool_alloc(n, sizeof *segments);
    size_t count = 0;
    for (size_t i = 0; i < n; i++) {
        if (!still[i]) {
            continue;
        }
        segment s = { i, i };
        while (s.last + 1 < n && still[s.last + 1]) {
            s.last++;
        }
        i = s.last;
        segment *previous = count > 0 ? &segments[count - 1] : NULL;
        if (previous != NULL && t[s.first] - t[previous->last] <= MERGE_GAP_S &&
            fabs(mean_of(angle + s.first, s.last - s.first + 1) -
                 mean_of(angle + previous->first, previous->last - previous->first + 1)) <
                max_std) {
            previous->last = s.last;
        } else {
            segments[count++] = s;
        }
    }

    size_t found = 0;
    for (size_t i = 0; i < count; i++) {
        found += measure_hold(t, angle, n, segments[i], min_hold_s, &holds[found]);
    }
    free(still);
    free(segments);
    return found;
}

hold_errors summarize_holds(const static_hold *holds, const double *refs, size_t n)
{
    hold_errors e = { 0.0, 0.0, 0.0, 0.0 };
    for (size_t i = 0; i < n; i++) {
        const double error = holds[i].mean_deg - refs[i];
        e.mae += fabs(error);
        e.rmse += error * error;
        e.bias += error;
        e.max_abs = fmax(e.max_abs, fabs(error));
    }
    e.mae /= (double)n;
    e.rmse = sqrt(e.rmse / (double)n);
    e.bias /= (double)n;
    return e;
}

/* ----------------------------------------------------------------
 * Command line
 * ---------------------------------------------------------------- */
static const char USAGE[] =
    "usage: analyze_static_holds [-h] [--ref REF [REF ...]] [--max-std MAX_STD]\n"
    "                            [--min-hold MIN_HOLD] [--plot PLOT]\n"
    "                            csv\n";

static const char HELP[] =
    "\n"
    "Static-hold accuracy analysis for Module 3 (camera knee angle vs reference).\n"
    "\n"
    "The subject holds the knee still at a sequence of reference angles (e.g. 0, 30,\n"
    "60, 90 degrees) for about 5 s each while the live pipeline records a CSV. The\n"
    "still periods are found automatically, the camera angle in the middle of each is\n"
    "averaged and compared with the angles measured with a goniometer.\n"
    "\n"
    "  csv                  CSV written by the live pipeline with --csv\n"
    "  --ref REF [REF ...]  reference (goniometer) angles, in hold order\n"
    "  --max-std MAX_STD    max rolling std (deg) to count as still (default 2.0)\n"
    "  --min-hold MIN_HOLD  min hold duration in seconds (default 2.5)\n"
    "  --plot PLOT          save a PNG plot to this path\n"
    "\n"
    "If the number of holds differs from --ref, check the plot and adjust --max-std\n"
    "or --min-hold.\n";

typedef struct {
    const char *csv;
    const char *plot;
    double *refs;
    size_t ref_count;
    double max_std;
    double min_hold_s;
} options;

TOOL_PRINTF(2, 3)
static int usage_error(FILE *err, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    (void)fputs(USAGE, err);
    (void)fputs("analyze_static_holds: error: ", err);
    (void)vfprintf(err, format, args);
    (void)fputc('\n', err);
    va_end(args);
    return 2;
}

/** @return 0 to go on, otherwise the exit code + 1. */
static int parse_options(int argc, char **argv, options *o, FILE *out, FILE *err)
{
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            (void)fputs(USAGE, out);
            (void)fputs(HELP, out);
            return 1;
        }
        if (tool_is_option(arg, "--ref")) {
            o->ref_count = 0;
            do {
                const char *value = tool_option_value(argc, argv, &i);
                if (value == NULL || !tool_parse_number(value, &o->refs[o->ref_count++])) {
                    return 1 + usage_error(err, "argument --ref: invalid number: '%s'",
                                           value ? value : "");
                }
            } while (strchr(arg, '=') == NULL && i + 1 < argc &&
                     strncmp(argv[i + 1], "--", 2) != 0);
        } else if (tool_is_option(arg, "--max-std") || tool_is_option(arg, "--min-hold")) {
            double *target = tool_is_option(arg, "--max-std") ? &o->max_std : &o->min_hold_s;
            const char *value = tool_option_value(argc, argv, &i);
            if (!tool_parse_number(value, target)) {
                return 1 + usage_error(err, "invalid number: '%s'", value ? value : "");
            }
        } else if (tool_is_option(arg, "--plot")) {
            o->plot = tool_option_value(argc, argv, &i);
            if (o->plot == NULL) {
                return 1 + usage_error(err, "argument %s: expected one argument", "--plot");
            }
        } else if (arg[0] == '-' && arg[1] != '\0') {
            return 1 + usage_error(err, "unrecognized arguments: %s", arg);
        } else if (o->csv == NULL) {
            o->csv = arg;
        } else {
            return 1 + usage_error(err, "unrecognized arguments: %s", arg);
        }
    }
    if (o->csv == NULL) {
        return 1 + usage_error(err, "the following arguments are required: %s", "csv");
    }
    return 0;
}

static void print_holds(const static_hold *holds, size_t count, const options *o, FILE *out)
{
    (void)fprintf(out, "%2s  %13s  %8s  %5s  %6s  %7s\n", "#", "time (s)", "camera", "std",
                  "ref", "error");
    for (size_t i = 0; i < count; i++) {
        const static_hold *h = &holds[i];
        (void)fprintf(out, "%2zu  %6.1f-%6.1f  %8.2f  %5.2f  ", i + 1, h->start_s, h->end_s,
                      h->mean_deg, h->std_deg);
        if (i < o->ref_count) {
            (void)fprintf(out, "%6.1f  %+7.2f\n", o->refs[i], h->mean_deg - o->refs[i]);
        } else {
            (void)fprintf(out, "%6s  %7s\n", "nan", "+nan");
        }
    }
}

/** Timestamps and raw angles of the valid frames; the frame count or -1. */
static long load_valid_frames(const char *path, double **t, double **angle, FILE *err)
{
    csv_table table;
    long n = 0;
    if (csv_load(path, &table) != 0) {
        (void)fprintf(err, "cannot read %s\n", path);
        return -1;
    }
    const int valid = csv_column(&table, "valid"), time = csv_column(&table, "timestamp_s");
    const int raw = csv_column(&table, "angle_raw_deg");
    *t = tool_alloc(table.rows, sizeof **t);
    *angle = tool_alloc(table.rows, sizeof **angle);
    for (size_t row = 0; row < table.rows; row++) {
        const char *is_valid = csv_cell(&table, row, valid);
        const char *text = csv_cell(&table, row, raw);
        if (is_valid == NULL || strcmp(is_valid, "1") != 0 || text == NULL || *text == '\0') {
            continue;
        }
        if (!tool_parse_number(csv_cell(&table, row, time), &(*t)[n]) ||
            !tool_parse_number(text, &(*angle)[n])) {
            (void)fprintf(err, "%s: bad number in data row %zu\n", path, row + 1);
            csv_free(&table);
            return -1;
        }
        n++;
    }
    csv_free(&table);
    return n;
}

static int report(const options *o, const double *t, const double *angle, size_t n, FILE *out,
                  FILE *err)
{
    static_hold *holds = tool_alloc(n, sizeof *holds);
    const size_t count = find_static_holds(t, angle, n, o->max_std, o->min_hold_s, holds);
    int code = 0;

    (void)fprintf(out, "%zu valid frames, %zu holds found\n\n", n, count);
    print_holds(holds, count, o, out);
    if (o->plot != NULL) {
        if (save_holds_plot(o->plot, t, angle, n, holds, count, o->refs, o->ref_count) != 0) {
            (void)fprintf(err, "cannot write %s\n", o->plot);
            free(holds);
            return 1;
        }
        (void)fprintf(out, "\nPlot saved to %s\n", o->plot);
    }
    if (o->ref_count == 0) {
        (void)fputs("\nPass --ref to compute errors.\n", out);
    } else if (o->ref_count != count) {
        (void)fprintf(out,
                      "\nWARNING: %zu holds found but %zu reference angles given. Check the "
                      "plot; adjust --max-std / --min-hold or --ref.\n",
                      count, o->ref_count);
        code = 2;
    } else {
        const hold_errors e = summarize_holds(holds, o->refs, count);
        (void)fprintf(out, "\nMAE  %.2f deg\n", e.mae);
        (void)fprintf(out, "RMSE %.2f deg\n", e.rmse);
        (void)fprintf(out, "Bias %+.2f deg  (camera - reference)\n", e.bias);
        (void)fprintf(out, "Max  %.2f deg\n", e.max_abs);
    }
    free(holds);
    return code;
}

int static_holds_main(int argc, char **argv, FILE *out, FILE *err)
{
    options o = { NULL, NULL, NULL, 0, 2.0, 2.5 };
    double *t = NULL, *angle = NULL;

    o.refs = tool_alloc((size_t)argc + 1, sizeof *o.refs);
    int code = parse_options(argc, argv, &o, out, err) - 1;
    if (code < 0) {
        const long n = load_valid_frames(o.csv, &t, &angle, err);
        code = 1;
        if (n > 0) {
            code = report(&o, t, angle, (size_t)n, out, err);
        } else if (n == 0) {
            (void)fputs("No valid frames in the CSV.\n", err);
        }
    }
    free(o.refs);
    free(t);
    free(angle);
    return code;
}
