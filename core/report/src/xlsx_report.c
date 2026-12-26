/**
 * @file xlsx_report.c
 * @brief Excel workbook of a session (see xlsx_report.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_report/xlsx_report.h"

#include <math.h>
#include <stdlib.h>
#include <xlsxwriter.h>

#include "kg_report/c_locale.h"

#define COLOR_LEFT 0x1AA3D9
#define COLOR_RIGHT 0xD9822B
#define COLOR_CAMERA 0xE0508C
#define COLOR_CAMERA_2 0x7D6BE8
#define COLOR_LINES 0x37474F
#define COLOR_GRID 0xD9DEE2
#define COLOR_HEADER 0xE8EEF2

#define DATA "Data"
#define SUMMARY "Summary"

/** Columns of the sheet Data. Those after the CSV columns are for the charts. */
enum {
    COLUMN_LEFT = 4,
    COLUMN_RIGHT = 5,
    COLUMN_SIDE = 6,
    COLUMN_CSV_COUNT = 11,
    COLUMN_TIME = 11,
    COLUMN_CAMERA = 12,
    COLUMN_MEAN = 13,
    COLUMN_DIFFERENCE = 14,
    COLUMN_SECOND = 15, /* the five cells of the second camera, and the same three results */
    COLUMN_SECOND_CAMERA = 20
};

/** Columns of the sheet Summary. */
enum { COLUMN_LABEL = 0, COLUMN_VALUE = 1, COLUMN_VALUE_RIGHT = 2, COLUMN_CHARTS = 6 };

typedef struct {
    lxw_format *header;
    lxw_format *header_right; /**< Above numbers */
    lxw_format *title;
    lxw_format *text;
    lxw_format *decimals[5]; /**< Number with so many decimals */
} formats_t;

/** The straight lines of the Bland-Altman chart on the sheet Summary. */
typedef struct {
    lxw_row_t first_row;
    bool present;
} limits_t;

static lxw_format *add_header(lxw_workbook *workbook)
{
    lxw_format *header = workbook_add_format(workbook);

    format_set_bold(header);
    format_set_bg_color(header, COLOR_HEADER);
    format_set_bottom(header, LXW_BORDER_THIN);
    format_set_text_wrap(header);
    format_set_align(header, LXW_ALIGN_VERTICAL_TOP);
    return header;
}

static formats_t add_formats(lxw_workbook *workbook)
{
    static const char *const number[5] = { "0", "0.0", "0.00", "0.000", "0.0000" };
    formats_t formats;

    formats.header = add_header(workbook);
    formats.header_right = add_header(workbook);
    format_set_align(formats.header_right, LXW_ALIGN_RIGHT);
    formats.title = workbook_add_format(workbook);
    format_set_bold(formats.title);
    format_set_font_size(formats.title, 13);
    formats.text = workbook_add_format(workbook);
    format_set_align(formats.text, LXW_ALIGN_LEFT);
    for (int i = 0; i < 5; i++) {
        formats.decimals[i] = workbook_add_format(workbook);
        format_set_num_format(formats.decimals[i], number[i]);
    }
    return formats;
}

/** For printing. */
static void fit_to_page_width(lxw_worksheet *sheet)
{
    worksheet_set_paper(sheet, 9); /* A4 */
    worksheet_set_landscape(sheet);
    worksheet_fit_to_pages(sheet, 1, 0);
}

/** A missing value stays an empty cell. */
static void write_number(lxw_worksheet *sheet, lxw_row_t row, lxw_col_t column, double value,
                         lxw_format *format)
{
    if (isfinite(value)) {
        worksheet_write_number(sheet, row, column, value, format);
    }
}

/* -------------------------------------------------------------- sheet Data */

static void write_side(lxw_worksheet *sheet, lxw_row_t row, lxw_col_t column, double side)
{
    if (side == KG_LEFT || side == KG_RIGHT) {
        worksheet_write_string(sheet, row, column, side == KG_LEFT ? "left" : "right", NULL);
    }
}

/** Valid camera angle, mean and difference: three columns from @p column on. */
static void write_pair(lxw_worksheet *sheet, lxw_row_t row, lxw_col_t column, double encoder,
                       double camera, const formats_t *formats)
{
    write_number(sheet, row, column, camera, formats->decimals[3]);
    write_number(sheet, row, column + 1, (encoder + camera) / 2.0, formats->decimals[3]);
    write_number(sheet, row, column + 2, camera - encoder, formats->decimals[3]);
}

static void write_data(lxw_worksheet *sheet, const kg_session_report_t *report,
                       const formats_t *formats)
{
    static const struct {
        const char *title;
        double width;
        int decimals;
    } columns[] = {
        { "timestamp_ms", 14, 0 },        { "seq", 10, 0 },
        { "left_count", 11, 0 },          { "right_count", 11, 0 },
        { "left_angle (deg)", 11, 4 },    { "right_angle (deg)", 11, 4 },
        { "camera_side", 13, 0 },          { "camera_angle (deg)", 13, 3 },
        { "camera_ankle (deg)", 13, 3 },  { "visibility (0-1)", 15, 3 },
        { "valid_flag", 10, 0 },          { "time (s)", 10, 3 },
        { "valid camera angle (deg)", 13, 3 },
        { "mean of encoder and camera (deg)", 17, 3 },
        { "camera - encoder (deg)", 13, 3 },
        { "camera2_side", 13, 0 },         { "camera2_angle (deg)", 13, 3 },
        { "camera2_ankle (deg)", 13, 3 }, { "camera2_visibility (0-1)", 15, 3 },
        { "camera2_valid", 10, 0 },       { "valid camera 2 angle (deg)", 13, 3 },
        { "mean of encoder and camera 2 (deg)", 17, 3 },
        { "camera 2 - encoder (deg)", 13, 3 },
    };
    const kg_session_columns_t *c = &report->columns;
    const double *values[] = { c->timestamp_ms, c->seq,          c->left_count,   c->right_count,
                               c->left_angle,   c->right_angle,  c->camera_side,  c->camera_angle,
                               c->camera_ankle, c->visibility,   c->valid };
    const double *second[] = { c->second_side, c->second_angle, c->second_ankle,
                               c->second_visibility, c->second_valid };
    const int count = c->second_side != NULL             ? COLUMN_SECOND_CAMERA + 3
                      : report->summary->agreement.n > 0 ? COLUMN_DIFFERENCE + 1
                                                         : COLUMN_TIME + 1;

    worksheet_set_row(sheet, 0, 45, NULL);
    for (int i = 0; i < count; i++) {
        lxw_col_t column = (lxw_col_t)i;

        worksheet_set_column(sheet, column, column, columns[i].width, NULL);
        worksheet_write_string(sheet, 0, column, columns[i].title,
                               i == COLUMN_SIDE || i == COLUMN_SECOND ? formats->header : formats->header_right);
    }
    worksheet_freeze_panes(sheet, 1, 0);
    worksheet_repeat_rows(sheet, 0, 0);
    fit_to_page_width(sheet);
    for (size_t i = 0; i < c->count; i++) {
        lxw_row_t row = (lxw_row_t)(i + 1);

        for (int column = 0; column < COLUMN_CSV_COUNT; column++) {
            if (column != COLUMN_SIDE) {
                write_number(sheet, row, (lxw_col_t)column, values[column][i],
                             formats->decimals[columns[column].decimals]);
            } else {
                write_side(sheet, row, COLUMN_SIDE, c->camera_side[i]);
            }
        }
        write_number(sheet, row, COLUMN_TIME, report->seconds[i], formats->decimals[3]);
        write_pair(sheet, row, COLUMN_CAMERA, report->encoder[i], report->camera[i], formats);
        if (c->second_side == NULL) {
            continue;
        }
        write_side(sheet, row, COLUMN_SECOND, c->second_side[i]);
        for (int k = 1; k < 5; k++) {
            write_number(sheet, row, (lxw_col_t)(COLUMN_SECOND + k), second[k][i],
                         formats->decimals[columns[COLUMN_SECOND + k].decimals]);
        }
        write_pair(sheet, row, COLUMN_SECOND_CAMERA, report->encoder[c->count + i],
                   report->camera[c->count + i], formats);
    }
}

/* ----------------------------------------------------------- sheet Summary */

static lxw_row_t write_sections(lxw_worksheet *sheet, const kg_session_report_t *report,
                                const formats_t *formats, lxw_row_t row)
{
    for (size_t i = 0; i < report->section_count; i++) {
        const kg_report_section_t *section = &report->sections[i];

        worksheet_write_string(sheet, row++, COLUMN_LABEL, section->title, formats->title);
        for (size_t f = 0; f < section->count; f++, row++) {
            worksheet_write_string(sheet, row, COLUMN_LABEL, section->fields[f].label, NULL);
            worksheet_write_string(sheet, row, COLUMN_VALUE, section->fields[f].value,
                                   formats->text);
        }
        row++;
    }
    return row;
}

static lxw_row_t write_results(lxw_worksheet *sheet, const kg_session_report_t *report,
                               const formats_t *formats, lxw_row_t row)
{
    kg_report_result_t results[KG_REPORT_RESULTS_MAX];
    size_t count = kg_report_results(report->summary, results);
    bool columns = false;

    worksheet_write_string(sheet, row++, COLUMN_LABEL, "Results", formats->title);
    for (size_t i = 0; i < count; i++, row++) {
        const kg_report_result_t *result = &results[i];
        lxw_format *format = formats->decimals[result->decimals];

        if (result->per_leg && !columns) {
            row += i > 0 ? 1 : 0;
            worksheet_write_string(sheet, row, COLUMN_LABEL,
                                   i > 0 ? "Camera against encoder" : "Encoder", formats->header);
            worksheet_write_string(sheet, row, COLUMN_VALUE, "Left", formats->header_right);
            worksheet_write_string(sheet, row++, COLUMN_VALUE_RIGHT, "Right",
                                   formats->header_right);
        } else if (!result->per_leg && columns) {
            row++;
        }
        columns = result->per_leg;
        worksheet_write_string(sheet, row, COLUMN_LABEL, result->label, NULL);
        write_number(sheet, row, COLUMN_VALUE, result->value[KG_LEFT], format);
        if (result->per_leg) {
            write_number(sheet, row, COLUMN_VALUE_RIGHT, result->value[KG_RIGHT], format);
        }
    }
    return row + 1;
}

/** Start and end of the three lines of the Bland-Altman chart. */
static limits_t write_limits(lxw_worksheet *sheet, const kg_session_report_t *report,
                             const formats_t *formats, lxw_row_t row)
{
    static const char *const titles[4] = { "Lines of the Bland-Altman chart (mean, deg)", "Bias",
                                           "Lower limit", "Upper limit" };
    const kg_agreement_t *a = &report->summary->agreement;
    double low = INFINITY;
    double high = -INFINITY;
    limits_t limits = { row + 1, a->n > 0 };

    if (!limits.present) {
        return limits;
    }
    for (size_t i = 0; i < kg_session_pair_count(&report->columns); i++) {
        double mean = (report->encoder[i] + report->camera[i]) / 2.0;

        if (isfinite(mean)) {
            low = mean < low ? mean : low;
            high = mean > high ? mean : high;
        }
    }
    for (int i = 0; i < 4; i++) {
        worksheet_write_string(sheet, row, (lxw_col_t)i, titles[i],
                               i == 0 ? formats->header : formats->header_right);
    }
    for (int i = 0; i < 2; i++) {
        const double values[4] = { i == 0 ? low : high, a->bias, a->lower_loa, a->upper_loa };

        for (int column = 0; column < 4; column++) {
            write_number(sheet, limits.first_row + (lxw_row_t)i, (lxw_col_t)column, values[column],
                         formats->decimals[2]);
        }
    }
    return limits;
}

/* ------------------------------------------------------------------ charts */

static void style_chart(lxw_chart *chart, const char *title, const char *x, const char *y)
{
    lxw_chart_font title_font = { .size = 13, .bold = LXW_TRUE };
    lxw_chart_font axis_font = { .size = 10, .bold = LXW_EXPLICIT_FALSE };
    lxw_chart_line grid = { .color = COLOR_GRID, .width = 0.75f };

    chart_title_set_name(chart, title);
    chart_title_set_name_font(chart, &title_font);
    chart_axis_set_name(chart->x_axis, x);
    chart_axis_set_name(chart->y_axis, y);
    chart_axis_set_name_font(chart->x_axis, &axis_font);
    chart_axis_set_name_font(chart->y_axis, &axis_font);
    chart_axis_set_num_format(chart->x_axis, "0");
    chart_axis_set_num_format(chart->y_axis, "0");
    chart_axis_major_gridlines_set_line(chart->y_axis, &grid);
    /* The axis names stay at the border when there are negative values. */
    chart_axis_set_label_position(chart->x_axis, LXW_CHART_AXIS_LABEL_POSITION_LOW);
    chart_axis_set_label_position(chart->y_axis, LXW_CHART_AXIS_LABEL_POSITION_LOW);
    chart_legend_set_position(chart, LXW_CHART_LEGEND_BOTTOM);
}

/** y over x, both from @p first to @p last in the sheet. */
static lxw_chart_series *add_line(lxw_chart *chart, const char *sheet, const char *name,
                                  lxw_row_t first, lxw_row_t last, lxw_col_t x, lxw_col_t y,
                                  lxw_color_t color, float width, uint8_t dash)
{
    lxw_chart_line line = { .color = color, .width = width, .dash_type = dash };
    lxw_chart_series *series = chart_add_series(chart, NULL, NULL);

    chart_series_set_categories(series, sheet, first, x, last, x);
    chart_series_set_values(series, sheet, first, y, last, y);
    chart_series_set_name(series, name);
    chart_series_set_line(series, &line);
    return series;
}

/*
 * Line charts with a real time axis: Excel calls them "scatter with straight
 * lines". Its other line chart places the rows at equal distances, so a pause
 * or lost packets would shift everything after them.
 */
static lxw_chart *angle_chart(lxw_workbook *workbook, const kg_session_report_t *report)
{
    lxw_chart *chart = workbook_add_chart(workbook, LXW_CHART_SCATTER_STRAIGHT);
    lxw_row_t last = (lxw_row_t)report->columns.count;

    style_chart(chart, "Knee angle over time", "Time (s)", "Knee flexion (deg)");
    add_line(chart, DATA, "Left encoder", 1, last, COLUMN_TIME, COLUMN_LEFT, COLOR_LEFT, 1.5f,
             LXW_CHART_LINE_DASH_SOLID);
    add_line(chart, DATA, "Right encoder", 1, last, COLUMN_TIME, COLUMN_RIGHT, COLOR_RIGHT, 1.5f,
             LXW_CHART_LINE_DASH_SOLID);
    if (report->summary->agreement.n > 0) {
        add_line(chart, DATA, "Camera", 1, last, COLUMN_TIME, COLUMN_CAMERA, COLOR_CAMERA, 1.5f,
                 LXW_CHART_LINE_DASH_DASH);
    }
    if (report->columns.second_side != NULL) {
        add_line(chart, DATA, "Camera 2", 1, last, COLUMN_TIME, COLUMN_SECOND_CAMERA,
                 COLOR_CAMERA_2, 1.5f, LXW_CHART_LINE_DASH_DASH);
    }
    chart_axis_set_min(chart->x_axis, 0);
    if (report->seconds[last - 1] > 0) {
        chart_axis_set_max(chart->x_axis, ceil(report->seconds[last - 1]));
    }
    return chart;
}

/** The pairs that write_pair() put into the sheet from @p column on. */
static void add_points(lxw_chart *chart, const char *name, lxw_row_t last, lxw_col_t column,
                       lxw_color_t color)
{
    lxw_chart_series *points = chart_add_series(chart, NULL, NULL);
    lxw_chart_fill fill = { .color = color };
    lxw_chart_line none = { .none = LXW_TRUE };
    lxw_chart_line marker_line = { .color = color, .width = 0.25f };

    chart_series_set_categories(points, DATA, 1, column + 1, last, column + 1);
    chart_series_set_values(points, DATA, 1, column + 2, last, column + 2);
    chart_series_set_name(points, name);
    chart_series_set_line(points, &none);
    chart_series_set_marker_type(points, LXW_CHART_MARKER_CIRCLE);
    chart_series_set_marker_size(points, 3);
    chart_series_set_marker_fill(points, &fill);
    chart_series_set_marker_line(points, &marker_line);
}

static lxw_chart *bland_altman_chart(lxw_workbook *workbook, const kg_session_report_t *report,
                                     limits_t limits)
{
    lxw_chart *chart = workbook_add_chart(workbook, LXW_CHART_SCATTER);
    lxw_row_t last = (lxw_row_t)report->columns.count;
    lxw_row_t row = limits.first_row;

    style_chart(chart, "Bland-Altman: camera against encoder",
                "Mean of encoder and camera angle (deg)", "Camera - encoder (deg)");
    chart_axis_set_num_format(chart->y_axis, "0.0");
    if (report->columns.second_side == NULL) {
        add_points(chart, "Pairs", last, COLUMN_CAMERA, COLOR_CAMERA);
    } else {
        add_points(chart, "Pairs, camera 1", last, COLUMN_CAMERA, COLOR_CAMERA);
        add_points(chart, "Pairs, camera 2", last, COLUMN_SECOND_CAMERA, COLOR_CAMERA_2);
    }
    chart_series_set_marker_type(add_line(chart, SUMMARY, "Bias", row, row + 1, 0, 1, COLOR_LINES,
                                          1.5f, LXW_CHART_LINE_DASH_SOLID),
                                 LXW_CHART_MARKER_NONE);
    chart_series_set_marker_type(add_line(chart, SUMMARY, "Lower 95 % limit", row, row + 1, 0, 2,
                                          COLOR_LINES, 1.25f, LXW_CHART_LINE_DASH_DASH),
                                 LXW_CHART_MARKER_NONE);
    chart_series_set_marker_type(add_line(chart, SUMMARY, "Upper 95 % limit", row, row + 1, 0, 3,
                                          COLOR_LINES, 1.25f, LXW_CHART_LINE_DASH_DASH),
                                 LXW_CHART_MARKER_NONE);
    return chart;
}

static void insert_charts(lxw_workbook *workbook, lxw_worksheet *sheet,
                          const kg_session_report_t *report, limits_t limits)
{
    lxw_chart_options size = { .x_scale = 2.0, .y_scale = 1.4 };

    if (report->columns.count == 0) {
        return;
    }
    worksheet_insert_chart_opt(sheet, 0, COLUMN_CHARTS, angle_chart(workbook, report), &size);
    if (limits.present) {
        worksheet_insert_chart_opt(sheet, 22, COLUMN_CHARTS,
                                   bland_altman_chart(workbook, report, limits), &size);
    }
}

/* ---------------------------------------------------------------- workbook */

static const char *write_workbook(const kg_session_report_t *report, const char *temporary_folder,
                                  char **data, size_t *size)
{
    const char *buffer = NULL;
    lxw_workbook_options options = {
        .constant_memory = LXW_TRUE,
        /* Releases before 1.2 (Ubuntu 24.04) declare both without `const`; neither changes them. */
        .tmpdir = (char *)temporary_folder,
        .output_buffer = (void *)&buffer,
        .output_buffer_size = size,
    };
    lxw_doc_properties properties = { .title = "Knee goniometer session" };
    lxw_workbook *workbook = workbook_new_opt(NULL, &options);
    lxw_worksheet *data_sheet = workbook != NULL ? workbook_add_worksheet(workbook, DATA) : NULL;
    lxw_worksheet *summary = data_sheet != NULL ? workbook_add_worksheet(workbook, SUMMARY) : NULL;
    lxw_error error;
    formats_t formats;
    lxw_row_t row;
    limits_t limits;

    if (summary == NULL) {
        lxw_workbook_free(workbook);
        return "No temporary file can be created.";
    }
    workbook_set_properties(workbook, &properties);
    formats = add_formats(workbook);
    write_data(data_sheet, report, &formats);

    worksheet_set_column(summary, COLUMN_LABEL, COLUMN_LABEL, 40, NULL);
    worksheet_set_column(summary, COLUMN_VALUE, COLUMN_VALUE + 2, 14, NULL);
    fit_to_page_width(summary);
    row = write_sections(summary, report, &formats, 0);
    row = write_results(summary, report, &formats, row);
    limits = write_limits(summary, report, &formats, row);
    insert_charts(workbook, summary, report, limits);
    worksheet_activate(summary);

    error = workbook_close(workbook);
    *data = (char *)buffer;
    if (error != LXW_NO_ERROR) {
        return lxw_strerror(error);
    }
    return buffer != NULL ? NULL : "The Excel file could not be created.";
}

const char *kg_xlsx_report(const kg_session_report_t *report, const char *temporary_folder,
                           char **data, size_t *size)
{
    kg_c_locale_t locale;
    const char *error;

    *data = NULL;
    *size = 0;
    if (report->columns.count > KG_XLSX_ROWS_MAX) {
        return "The recording has more rows than an Excel sheet can hold. "
               "Export it as CSV or text.";
    }
    kg_c_locale_begin(&locale);
    error = write_workbook(report, temporary_folder, data, size);
    kg_c_locale_end(&locale);
    if (error != NULL) {
        free(*data);
        *data = NULL;
    }
    return error;
}
