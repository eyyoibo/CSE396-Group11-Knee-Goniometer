/**
 * @file session_summary.c
 * @brief Reading and summary of a session recording (see kg/session_summary.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/session_summary.h"

#include <math.h>
#include <string.h>

#include "text.h"

#define HALF_RANGE (UINT32_C(1) << 31)
#define RATE_SPACING_LIMIT_MS 1500 /* slowest rate is 1 Hz; longer is a pause */

/* ----------------------------------------------------------------- reading */

static bool equals(kg_span_t text, const char *expected)
{
    return text.length == strlen(expected) && memcmp(text.start, expected, text.length) == 0;
}

static bool parse_u32(kg_span_t text, uint32_t *out)
{
    uint64_t value = 0;

    text = kg_trim(text);
    if (text.length == 0 || text.length > 10) {
        return false;
    }
    for (size_t i = 0; i < text.length; i++) {
        if (text.start[i] < '0' || text.start[i] > '9') {
            return false;
        }
        value = value * 10 + (uint64_t)(text.start[i] - '0');
    }
    *out = (uint32_t)value;
    return value <= UINT32_MAX;
}

/** An empty cell is NaN. */
static bool parse_angle(kg_span_t text, double *out)
{
    if (kg_trim(text).length == 0) {
        *out = NAN;
        return true;
    }
    return kg_parse_double(text, out);
}

static bool parse_side(kg_span_t text, kg_side_t *out)
{
    text = kg_trim(text);
    if (text.length == 0) {
        *out = KG_SIDE_NONE;
    } else if (equals(text, "left")) {
        *out = KG_LEFT;
    } else if (equals(text, "right")) {
        *out = KG_RIGHT;
    } else {
        return false;
    }
    return true;
}

static bool parse_flag(kg_span_t text, bool *out)
{
    text = kg_trim(text);
    *out = equals(text, "1");
    return *out || equals(text, "0");
}

/** The five cells of a camera. */
static bool parse_camera(const kg_span_t *cell, kg_session_camera_t *out)
{
    return parse_side(cell[0], &out->side) && parse_angle(cell[1], &out->angle)
           && parse_angle(cell[2], &out->ankle) && parse_angle(cell[3], &out->visibility)
           && parse_flag(cell[4], &out->valid);
}

/** Splits at the commas; returns the number of cells, at most @p capacity + 1. */
static int split(kg_span_t line, kg_span_t *cell, int capacity)
{
    int count = 0;
    size_t start = 0;

    for (size_t i = 0; i <= line.length; i++) {
        if (i < line.length && line.start[i] != ',') {
            continue;
        }
        if (count == capacity) {
            return capacity + 1;
        }
        cell[count++] = (kg_span_t){ line.start + start, i - start };
        start = i + 1;
    }
    return count;
}

kg_status_t kg_session_csv_parse_row(const char *line, size_t length, int columns,
                                     kg_session_row_t *out)
{
    kg_span_t cell[KG_SESSION_CSV_COLUMNS];
    kg_session_row_t row = { 0, 0, 0, 0, NAN, NAN, KG_SIDE_NONE, NAN, NAN, NAN, false };

    if (line == NULL || out == NULL
        || (columns != KG_SESSION_CSV_COLUMNS && columns != KG_SESSION_CSV_ENCODER_COLUMNS)) {
        return KG_ERR_ARGUMENT;
    }
    if (split((kg_span_t){ line, length }, cell, columns) != columns
        || !parse_u32(cell[0], &row.timestamp_ms) || !parse_u32(cell[1], &row.seq)
        || !kg_parse_i32(cell[2], &row.left_count) || !kg_parse_i32(cell[3], &row.right_count)
        || !parse_angle(cell[4], &row.left_angle) || !parse_angle(cell[5], &row.right_angle)) {
        return KG_ERR_FORMAT;
    }
    if (columns == KG_SESSION_CSV_COLUMNS) {
        kg_session_camera_t camera;

        if (!parse_camera(cell + KG_SESSION_CSV_ENCODER_COLUMNS, &camera)) {
            return KG_ERR_FORMAT;
        }
        row.camera_side = camera.side;
        row.camera_angle = camera.angle;
        row.camera_ankle = camera.ankle;
        row.visibility = camera.visibility;
        row.valid = camera.valid;
    }
    *out = row;
    return KG_OK;
}

/** A row with the cells of the second camera behind it. */
static bool parse_two_cameras(kg_span_t line, kg_session_row_t *row, kg_session_camera_t *second)
{
    kg_span_t cell[KG_SESSION_CSV_TWO_CAMERAS];
    kg_session_camera_t camera;
    kg_span_t first;

    if (split(line, cell, KG_SESSION_CSV_TWO_CAMERAS) != KG_SESSION_CSV_TWO_CAMERAS
        || !parse_camera(cell + KG_SESSION_CSV_COLUMNS, &camera)) {
        return false;
    }
    first = cell[KG_SESSION_CSV_COLUMNS - 1];
    first.length += (size_t)(first.start - line.start);
    if (kg_session_csv_parse_row(line.start, first.length, KG_SESSION_CSV_COLUMNS, row) != KG_OK) {
        return false;
    }
    *second = camera;
    return true;
}

/** Takes the next line without its LF; @p complete is false if the LF is missing. */
static kg_span_t take_line(kg_session_reader_t *reader, bool *complete)
{
    size_t left = (size_t)(reader->end - reader->next);
    const char *newline = left > 0 ? memchr(reader->next, '\n', left) : NULL;
    kg_span_t line = { reader->next, left };

    *complete = newline != NULL;
    if (newline != NULL) {
        line.length = (size_t)(newline - reader->next);
        reader->next = newline + 1;
    } else {
        reader->next = reader->end;
    }
    return line;
}

kg_status_t kg_session_reader_init(kg_session_reader_t *reader, const char *text, size_t length)
{
    static const char encoder_header[] = "timestamp_ms,seq,left_count,right_count,left_angle,"
                                         "right_angle";
    kg_span_t header;
    bool complete;

    if (reader == NULL || text == NULL) {
        return KG_ERR_ARGUMENT;
    }
    *reader = (kg_session_reader_t){ .next = text,
                                     .end = text + length,
                                     .second = { KG_SIDE_NONE, NAN, NAN, NAN, false } };
    if (length >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
        reader->next += 3;
    }
    header = kg_trim(take_line(reader, &complete));
    if (equals(header, KG_SESSION_CSV_HEADER)) {
        reader->columns = KG_SESSION_CSV_COLUMNS;
    } else if (equals(header, KG_SESSION_CSV_HEADER KG_SESSION_CSV_SECOND_HEADER)) {
        reader->columns = KG_SESSION_CSV_TWO_CAMERAS;
    } else if (equals(header, encoder_header)) {
        reader->columns = KG_SESSION_CSV_ENCODER_COLUMNS;
    } else {
        reader->next = reader->end;
        return KG_ERR_FORMAT;
    }
    return KG_OK;
}

bool kg_session_reader_next(kg_session_reader_t *reader, kg_session_row_t *row)
{
    while (reader->next < reader->end) {
        bool complete;
        kg_span_t line = take_line(reader, &complete);
        /* Without the flag at the end nothing shows that the last angle was cut. */
        bool cut = !complete && reader->columns == KG_SESSION_CSV_ENCODER_COLUMNS;

        if (kg_trim(line).length == 0) {
            continue;
        }
        if (!cut
            && (reader->columns == KG_SESSION_CSV_TWO_CAMERAS
                    ? parse_two_cameras(line, row, &reader->second)
                    : kg_session_csv_parse_row(line.start, line.length, reader->columns, row)
                          == KG_OK)) {
            reader->rows++;
            return true;
        }
        reader->damaged++;
    }
    return false;
}

/* ----------------------------------------------------------------- summary */

/** From one packet to the next one. */
typedef struct {
    uint32_t seq;     /**< 1 = nothing lost          */
    uint32_t time_ms; /**< 0 after a restart         */
    bool restart;
} step_t;

/** Unsigned differences, so the wrap of both 32-bit counters is no restart. */
static step_t step_to(const kg_session_columns_t *columns, size_t i)
{
    step_t step = {
        (uint32_t)columns->seq[i] - (uint32_t)columns->seq[i - 1],
        (uint32_t)columns->timestamp_ms[i] - (uint32_t)columns->timestamp_ms[i - 1],
        false,
    };

    if (step.seq == 0 || step.seq > HALF_RANGE || step.time_ms > HALF_RANGE) {
        return (step_t){ 0, 0, true };
    }
    return step;
}

void kg_session_time(const kg_session_columns_t *columns, double *seconds)
{
    double milliseconds = 0.0;

    for (size_t i = 0; i < columns->count; i++) {
        milliseconds += i > 0 ? step_to(columns, i).time_ms : 0.0;
        seconds[i] = milliseconds / 1000.0;
    }
}

size_t kg_session_pair_count(const kg_session_columns_t *columns)
{
    return columns->second_side != NULL ? 2 * columns->count : columns->count;
}

/** The pairs of one camera, whose columns are @p side, @p angle and @p valid. */
static void camera_pairs(const kg_session_columns_t *columns, const double *side,
                         const double *angle, const double *valid, double *encoder, double *camera)
{
    for (size_t i = 0; i < columns->count; i++) {
        double knee = side[i] == KG_LEFT    ? columns->left_angle[i]
                      : side[i] == KG_RIGHT ? columns->right_angle[i]
                                            : NAN;
        bool pair = valid[i] == 1.0 && isfinite(knee) && isfinite(angle[i]);

        encoder[i] = pair ? knee : NAN;
        camera[i] = pair ? angle[i] : NAN;
    }
}

void kg_session_pairs(const kg_session_columns_t *columns, double *encoder, double *camera)
{
    camera_pairs(columns, columns->camera_side, columns->camera_angle, columns->valid, encoder,
                 camera);
    if (columns->second_side != NULL) {
        camera_pairs(columns, columns->second_side, columns->second_angle, columns->second_valid,
                     encoder + columns->count, camera + columns->count);
    }
}

static kg_angle_range_t angle_range(const double *angle, size_t count)
{
    kg_angle_range_t range = { 0, NAN, NAN, NAN, NAN };
    double sum = 0.0;

    for (size_t i = 0; i < count; i++) {
        if (!isfinite(angle[i])) {
            continue;
        }
        if (range.count == 0) {
            range.min = angle[i];
            range.max = angle[i];
        }
        range.min = angle[i] < range.min ? angle[i] : range.min;
        range.max = angle[i] > range.max ? angle[i] : range.max;
        range.count++;
        sum += angle[i];
    }
    if (range.count > 0) {
        range.mean = sum / (double)range.count;
        range.rom = range.max - range.min;
    }
    return range;
}

/** Duration, rate, lost packets and restarts. */
static void add_stream(const kg_session_columns_t *columns, kg_session_summary_t *out)
{
    double total_ms = 0.0;
    double steady_ms = 0.0;
    double steady_steps = 0.0;

    for (size_t i = 1; i < columns->count; i++) {
        step_t step = step_to(columns, i);

        if (step.restart) {
            out->restarts++;
            continue;
        }
        out->lost += step.seq - 1;
        total_ms += step.time_ms;
        if (step.seq == 1 && step.time_ms <= RATE_SPACING_LIMIT_MS) {
            steady_ms += step.time_ms;
            steady_steps++;
        }
    }
    out->duration_s = total_ms / 1000.0;
    out->rate_hz = steady_ms > 0.0 ? 1000.0 * steady_steps / steady_ms : NAN;
    if (out->lost > 0) {
        out->loss_percent =
            100.0 * (double)out->lost / ((double)out->lost + (double)columns->count);
    }
}

void kg_session_summary(const kg_session_columns_t *columns, const double *encoder,
                        const double *camera, kg_session_summary_t *out)
{
    const size_t pairs = kg_session_pair_count(columns);

    memset(out, 0, sizeof(*out));
    out->rows = columns->count;
    add_stream(columns, out);
    out->leg[KG_LEFT] = angle_range(columns->left_angle, columns->count);
    out->leg[KG_RIGHT] = angle_range(columns->right_angle, columns->count);
    for (size_t i = 0; i < pairs; i++) {
        if (isfinite(camera[i])) {
            double side = i < columns->count ? columns->camera_side[i]
                                             : columns->second_side[i - columns->count];

            out->camera_pairs[side == KG_RIGHT ? KG_RIGHT : KG_LEFT]++;
        }
    }
    out->camera_side = out->camera_pairs[KG_LEFT] + out->camera_pairs[KG_RIGHT] == 0
                           ? KG_SIDE_NONE
                       : out->camera_pairs[KG_RIGHT] > out->camera_pairs[KG_LEFT] ? KG_RIGHT
                                                                                 : KG_LEFT;
    kg_agreement(encoder, camera, pairs, &out->agreement);
}
