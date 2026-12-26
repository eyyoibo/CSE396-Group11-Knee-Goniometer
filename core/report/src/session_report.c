/**
 * @file session_report.c
 * @brief Results and text report of a session (see session_report.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_report/session_report.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "kg_report/c_locale.h"

#define LABEL_WIDTH 36
#define NUMBER_WIDTH 12

/* ----------------------------------------------------------------- results */

static kg_report_result_t single(const char *label, int decimals, double value)
{
    return (kg_report_result_t){ label, decimals, false, { value, NAN } };
}

static kg_report_result_t per_leg(const char *label, int decimals, double left, double right)
{
    return (kg_report_result_t){ label, decimals, true, { left, right } };
}

size_t kg_report_results(const kg_session_summary_t *s,
                         kg_report_result_t results[KG_REPORT_RESULTS_MAX])
{
    const kg_angle_range_t *left = &s->leg[KG_LEFT];
    const kg_angle_range_t *right = &s->leg[KG_RIGHT];
    const kg_agreement_t *a = &s->agreement;
    size_t n = 0;

    results[n++] = per_leg("Minimum angle (deg)", 2, left->min, right->min);
    results[n++] = per_leg("Maximum angle (deg)", 2, left->max, right->max);
    results[n++] = per_leg("Mean angle (deg)", 2, left->mean, right->mean);
    results[n++] = per_leg("Range of motion (deg)", 2, left->rom, right->rom);
    results[n++] = single("Duration (s)", 2, s->duration_s);
    results[n++] = single("Packets", 0, (double)s->rows);
    results[n++] = single("Packet rate (Hz)", 1, s->rate_hz);
    results[n++] = single("Lost packets", 0, (double)s->lost);
    results[n++] = single("Lost packets (%)", 2, s->loss_percent);
    results[n++] = single("Restarts of the device", 0, (double)s->restarts);
    if (a->n == 0) {
        return n;
    }
    results[n++] = per_leg("Rows with a valid camera angle", 0,
                           (double)s->camera_pairs[KG_LEFT], (double)s->camera_pairs[KG_RIGHT]);
    results[n++] = single("Mean absolute error, MAE (deg)", 2, a->mae);
    results[n++] = single("Root mean square error, RMSE (deg)", 2, a->rmse);
    results[n++] = single("Bias, camera - encoder (deg)", 2, a->bias);
    results[n++] = single("Standard deviation (deg)", 2, a->sd);
    results[n++] = single("Lower 95 % limit of agreement (deg)", 2, a->lower_loa);
    results[n++] = single("Upper 95 % limit of agreement (deg)", 2, a->upper_loa);
    results[n++] = single("Largest encoder angle (deg)", 2, a->peak_flexion);
    results[n++] = single("Camera - encoder there (deg)", 2, a->peak_discrepancy);
    return n;
}

/* -------------------------------------------------------------------- text */

typedef struct {
    kg_text_sink_t sink;
    void *user;
    bool ok;
} writer_t;

static void put(writer_t *writer, const char *text)
{
    writer->ok = writer->ok && writer->sink(writer->user, text, strlen(text));
}

/** For short lines without text of the user. */
static void put_format(writer_t *writer, const char *format, ...)
{
    char line[256];
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    put(writer, line);
}

static void put_title(writer_t *writer, const char *title)
{
    put_format(writer, "\r\n%s\r\n", title);
    for (size_t i = 0; i < strlen(title); i++) {
        put(writer, "-");
    }
    put(writer, "\r\n");
}

static void put_sections(writer_t *writer, const kg_session_report_t *report)
{
    for (size_t i = 0; i < report->section_count; i++) {
        const kg_report_section_t *section = &report->sections[i];

        put_title(writer, section->title);
        for (size_t f = 0; f < section->count; f++) {
            put_format(writer, "%-*s  ", LABEL_WIDTH, section->fields[f].label);
            put(writer, section->fields[f].value);
            put(writer, "\r\n");
        }
    }
}

static void put_number(writer_t *writer, double value, int decimals)
{
    if (isfinite(value)) {
        put_format(writer, "%*.*f", NUMBER_WIDTH, decimals, value);
    } else {
        put_format(writer, "%*s", NUMBER_WIDTH, "-");
    }
}

static void put_results(writer_t *writer, const kg_session_report_t *report)
{
    kg_report_result_t results[KG_REPORT_RESULTS_MAX];
    size_t count = kg_report_results(report->summary, results);
    bool columns = false; /* the last line had a value for each leg */

    put_title(writer, "Summary");
    for (size_t i = 0; i < count; i++) {
        const kg_report_result_t *result = &results[i];

        if (result->per_leg && !columns) {
            put_format(writer, "%s%-*s  %*s%*s\r\n", i > 0 ? "\r\n" : "", LABEL_WIDTH,
                       i > 0 ? "Camera against encoder" : "Encoder", NUMBER_WIDTH, "Left",
                       NUMBER_WIDTH, "Right");
        } else if (!result->per_leg && columns) {
            put(writer, "\r\n");
        }
        columns = result->per_leg;
        put_format(writer, "%-*s  ", LABEL_WIDTH, result->label);
        put_number(writer, result->value[KG_LEFT], result->decimals);
        if (result->per_leg) {
            put_number(writer, result->value[KG_RIGHT], result->decimals);
        }
        put(writer, "\r\n");
    }
}

/** The rows of the CSV file with tabs instead of commas. */
static void put_table(writer_t *writer, const kg_session_columns_t *c)
{
    put_title(writer, "Data");
    put(writer, "timestamp_ms\tseq\tleft_count\tright_count\tleft_angle (deg)\tright_angle (deg)\t"
                "camera_side\tcamera_angle (deg)\tcamera_ankle (deg)\tvisibility (0-1)\t"
                "valid_flag");
    put(writer, c->second_side != NULL ? "\tcamera2_side\tcamera2_angle (deg)\t"
                                         "camera2_ankle (deg)\tcamera2_visibility (0-1)\t"
                                         "camera2_valid\r\n"
                                       : "\r\n");
    for (size_t i = 0; i < c->count && writer->ok; i++) {
        const kg_session_row_t row = {
            (uint32_t)c->timestamp_ms[i], (uint32_t)c->seq[i],     (int32_t)c->left_count[i],
            (int32_t)c->right_count[i],   c->left_angle[i],        c->right_angle[i],
            (kg_side_t)c->camera_side[i], c->camera_angle[i],      c->camera_ankle[i],
            c->visibility[i],             c->valid[i] == 1.0,
        };
        char line[2 * KG_SESSION_CSV_ROW_MAX];

        if (kg_session_csv_row(&row, KG_SESSION_CSV_DESKTOP_DECIMALS, line, sizeof(line))
            != KG_OK) {
            writer->ok = false;
            return;
        }
        if (c->second_side != NULL) {
            const kg_session_camera_t second = {
                (kg_side_t)c->second_side[i], c->second_angle[i],      c->second_ankle[i],
                c->second_visibility[i],      c->second_valid[i] == 1.0,
            };
            const size_t length = strlen(line);

            if (kg_session_csv_second(&second, line + length, sizeof(line) - length) != KG_OK) {
                writer->ok = false;
                return;
            }
        }
        for (char *comma = strchr(line, ','); comma != NULL; comma = strchr(comma, ',')) {
            *comma = '\t';
        }
        put(writer, line);
        put(writer, "\r\n");
    }
}

bool kg_text_report(const kg_session_report_t *report, kg_text_sink_t sink, void *user)
{
    writer_t writer = { sink, user, true };
    kg_c_locale_t locale;

    kg_c_locale_begin(&locale);
    put(&writer, "\xEF\xBB\xBF"
                 "KNEE GONIOMETER - SESSION REPORT\r\n"
                 "================================\r\n");
    put_sections(&writer, report);
    put_results(&writer, report);
    put_table(&writer, &report->columns);
    kg_c_locale_end(&locale);
    return writer.ok;
}
