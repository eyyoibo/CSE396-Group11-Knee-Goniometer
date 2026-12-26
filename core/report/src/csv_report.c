/**
 * @file csv_report.c
 * @brief A report from the text of a recording, see csv_report.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_report/csv_report.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "kg_report/session_report.h"
#include "kg_report/xlsx_report.h"

static const char NO_MEMORY[] = "There is not enough memory for the report.";

/* ------------------------------------------------------------------ header */

typedef struct {
    char *text; /**< Copy of the header, cut into strings */
    kg_report_section_t *sections;
    kg_report_field_t *fields;
    size_t section_count;
} header_t;

static void free_header(header_t *header)
{
    free(header->text);
    free(header->sections);
    free(header->fields);
}

/** The next line as a string, or NULL at the end. */
static char *next_line(char **rest)
{
    char *line = *rest;
    char *end;

    if (*line == '\0') {
        return NULL;
    }
    end = line + strcspn(line, "\r\n");
    *rest = end + strspn(end, "\r\n");
    *end = '\0';
    return line;
}

/** At least as many as next_line() finds, whatever ends the lines. */
static size_t count_lines(const char *text, size_t length)
{
    size_t lines = 1;

    for (size_t i = 0; i < length; i++) {
        lines += text[i] == '\n' || text[i] == '\r';
    }
    return lines;
}

static const char *read_header(const char *text, size_t length, header_t *out)
{
    const size_t lines = count_lines(text, length);
    size_t field_count = 0;
    kg_report_section_t *section = NULL;
    char *rest;

    *out = (header_t){ 0 };
    out->text = calloc(length + 1, 1);
    out->sections = calloc(lines, sizeof(*out->sections));
    out->fields = calloc(lines, sizeof(*out->fields));
    if (out->text == NULL || out->sections == NULL || out->fields == NULL) {
        return NO_MEMORY;
    }
    if (length > 0) {
        memcpy(out->text, text, length);
    }
    rest = out->text + strspn(out->text, "\r\n");
    for (char *line = next_line(&rest); line != NULL; line = next_line(&rest)) {
        char *tab = strchr(line, '\t');

        if (line[0] == '#' && line[1] == ' ') {
            section = &out->sections[out->section_count++];
            section->title = line + 2;
            section->fields = &out->fields[field_count];
        } else if (section != NULL && tab != NULL) {
            *tab = '\0';
            out->fields[field_count++] = (kg_report_field_t){ line, tab + 1 };
            section->count++;
        } else {
            return "The header of the report is damaged.";
        }
    }
    return NULL;
}

/* --------------------------------------------------------------- recording */

enum { TIME, SEQ, LEFT_COUNT, RIGHT_COUNT, LEFT_ANGLE, RIGHT_ANGLE, SIDE, ANGLE, ANKLE, VISIBILITY,
       VALID, SIDE_2, ANGLE_2, ANKLE_2, VISIBILITY_2, VALID_2, SECONDS, ENCODER, ENCODER_2, CAMERA,
       CAMERA_2, COLUMNS };

static const char *read_rows(const char *csv, size_t length, double **values, size_t *count,
                             bool *two_cameras)
{
    kg_session_reader_t reader;
    kg_session_row_t row;
    size_t capacity = 1;
    size_t n = 0;
    double *v;

    if (kg_session_reader_init(&reader, csv, length) != KG_OK) {
        return "This is not a recording of the knee goniometer.";
    }
    for (size_t i = 0; i < length; i++) {
        capacity += csv[i] == '\n';
    }
    if (capacity > SIZE_MAX / (COLUMNS * sizeof(*v))) {
        return NO_MEMORY;
    }
    *values = v = calloc(capacity * COLUMNS, sizeof(*v));
    if (v == NULL) {
        return NO_MEMORY;
    }
    while (n < capacity && kg_session_reader_next(&reader, &row)) {
        const double cells[SECONDS] = { row.timestamp_ms, row.seq,          row.left_count,
                                        row.right_count,  row.left_angle,   row.right_angle,
                                        row.camera_side,  row.camera_angle, row.camera_ankle,
                                        row.visibility,   row.valid,
                                        reader.second.side, reader.second.angle,
                                        reader.second.ankle, reader.second.visibility,
                                        reader.second.valid };

        for (size_t c = 0; c < SECONDS; c++) {
            v[c * capacity + n] = cells[c];
        }
        n++;
    }
    /* One column after the other, without the room of the damaged lines. */
    for (size_t c = 1; c < SECONDS; c++) {
        memmove(v + c * n, v + c * capacity, n * sizeof(*v));
    }
    *count = n;
    *two_cameras = reader.columns == KG_SESSION_CSV_TWO_CAMERAS;
    return NULL;
}

/* ------------------------------------------------------------------ output */

typedef struct {
    char *data;
    size_t size;
    size_t capacity;
} buffer_t;

static bool append(void *user, const char *text, size_t length)
{
    buffer_t *buffer = user;

    if (length > buffer->capacity - buffer->size) {
        const size_t capacity = 2 * buffer->capacity + length + 4096;
        char *data = realloc(buffer->data, capacity);

        if (data == NULL) {
            return false;
        }
        buffer->data = data;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->size, text, length);
    buffer->size += length;
    return true;
}

static const char *write_report(kg_report_kind_t kind, const kg_session_report_t *report,
                                const char *temporary_folder, char **data, size_t *size)
{
    buffer_t buffer = { 0 };

    if (kind == KG_REPORT_WORKBOOK) {
        return kg_xlsx_report(report, temporary_folder, data, size);
    }
    if (!kg_text_report(report, append, &buffer)) {
        free(buffer.data);
        return NO_MEMORY;
    }
    *data = buffer.data;
    *size = buffer.size;
    return NULL;
}

const char *kg_report_from_csv(kg_report_kind_t kind, const char *csv, size_t csv_length,
                               const char *header, size_t header_length,
                               const char *temporary_folder, char **data, size_t *size)
{
    header_t head;
    double *v = NULL;
    size_t n = 0;
    bool two = false;
    const char *error;

    *data = NULL;
    *size = 0;
    if (kind != KG_REPORT_TEXT && kind != KG_REPORT_WORKBOOK) {
        return "This kind of report does not exist.";
    }
    error = read_header(header, header_length, &head);
    if (error == NULL) {
        error = read_rows(csv, csv_length, &v, &n, &two);
    }
    if (error == NULL) {
        const kg_session_columns_t columns = {
            n,           v + TIME * n,       v + SEQ * n,         v + LEFT_COUNT * n,
            v + RIGHT_COUNT * n, v + LEFT_ANGLE * n, v + RIGHT_ANGLE * n, v + SIDE * n,
            v + ANGLE * n, v + ANKLE * n,    v + VISIBILITY * n,  v + VALID * n,
            two ? v + SIDE_2 * n : NULL,     two ? v + ANGLE_2 * n : NULL,
            two ? v + ANKLE_2 * n : NULL,    two ? v + VISIBILITY_2 * n : NULL,
            two ? v + VALID_2 * n : NULL
        };
        kg_session_summary_t summary;
        const kg_session_report_t report = { head.sections,   head.section_count, columns,
                                             v + SECONDS * n, v + ENCODER * n,    v + CAMERA * n,
                                             &summary };

        kg_session_time(&columns, v + SECONDS * n);
        kg_session_pairs(&columns, v + ENCODER * n, v + CAMERA * n);
        kg_session_summary(&columns, v + ENCODER * n, v + CAMERA * n, &summary);
        error = write_report(kind, &report, temporary_folder, data, size);
    }
    free(v);
    free_header(&head);
    return error;
}
