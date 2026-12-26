/**
 * @file session_csv.c
 * @brief Session recording text (see kg/session_csv.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/session_csv.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "text.h"

#define CAMERA_DECIMALS 3

/** Text that is built piece by piece; @c ok turns false when it does not fit. */
typedef struct {
    char *out;
    size_t capacity;
    size_t length;
    bool ok;
} writer_t;

static void add_text(writer_t *writer, const char *text)
{
    size_t length = strlen(text);

    if (!writer->ok || length >= writer->capacity - writer->length) {
        writer->ok = false;
        return;
    }
    memcpy(writer->out + writer->length, text, length + 1);
    writer->length += length;
}

/** A comma and the number, or only the comma if it is not finite. */
static void add_number(writer_t *writer, double value, int decimals)
{
    char cell[64] = "";

    add_text(writer, ",");
    if (isfinite(value)) {
        writer->ok = writer->ok && kg_format_f(value, decimals, cell, sizeof(cell)) > 0;
        add_text(writer, cell);
    }
}

/** The five cells of a camera, each with a comma before it. */
static void add_camera(writer_t *writer, const kg_session_camera_t *camera)
{
    add_text(writer, camera->side == KG_LEFT    ? ",left"
                     : camera->side == KG_RIGHT ? ",right"
                                                : ",");
    add_number(writer, camera->angle, CAMERA_DECIMALS);
    add_number(writer, camera->ankle, CAMERA_DECIMALS);
    add_number(writer, camera->visibility, CAMERA_DECIMALS);
    add_text(writer, camera->valid ? ",1" : ",0");
}

kg_status_t kg_session_csv_row(const kg_session_row_t *row, int encoder_decimals, char *out,
                               size_t capacity)
{
    writer_t writer = { out, capacity, 0, true };
    char integers[64];

    if (row == NULL || out == NULL || capacity == 0) {
        return KG_ERR_ARGUMENT;
    }
    snprintf(integers, sizeof(integers), "%" PRIu32 ",%" PRIu32 ",%" PRId32 ",%" PRId32,
             row->timestamp_ms, row->seq, row->left_count, row->right_count);
    add_text(&writer, integers);
    add_number(&writer, row->left_angle, encoder_decimals);
    add_number(&writer, row->right_angle, encoder_decimals);
    add_camera(&writer, &(kg_session_camera_t){ row->camera_side, row->camera_angle,
                                                row->camera_ankle, row->visibility, row->valid });
    return writer.ok ? KG_OK : KG_ERR_SIZE;
}

kg_status_t kg_session_csv_second(const kg_session_camera_t *camera, char *out, size_t capacity)
{
    writer_t writer = { out, capacity, 0, true };

    if (camera == NULL || out == NULL || capacity == 0) {
        return KG_ERR_ARGUMENT;
    }
    add_camera(&writer, camera);
    return writer.ok ? KG_OK : KG_ERR_SIZE;
}

/* --------------------------------------------------------------- file name */

static void add_label(writer_t *writer, const char *text)
{
    size_t first = writer->length;

    add_text(writer, text);
    for (size_t i = first; writer->ok && i < writer->length; i++) {
        unsigned char c = (unsigned char)writer->out[i];

        if (c < 0x20 || strchr("<>:\"/\\|?*", c) != NULL) {
            writer->out[i] = '-';
        }
    }
}

kg_status_t kg_file_label(const char *text, char *out, size_t capacity)
{
    writer_t writer = { out, capacity, 0, true };

    if (text == NULL || out == NULL || capacity == 0) {
        return KG_ERR_ARGUMENT;
    }
    add_label(&writer, text);
    return writer.ok ? KG_OK : KG_ERR_SIZE;
}

kg_status_t kg_session_file_name(const kg_session_time_t *start, const char *subject,
                                 const char *task, char *out, size_t capacity)
{
    writer_t writer = { out, capacity, 0, true };
    char prefix[96];

    if (start == NULL || subject == NULL || task == NULL || out == NULL || capacity == 0) {
        return KG_ERR_ARGUMENT;
    }
    snprintf(prefix, sizeof(prefix), "session_%04d%02d%02d_%02d%02d%02d_", start->year,
             start->month, start->day, start->hour, start->minute, start->second);
    add_text(&writer, prefix);
    add_label(&writer, subject);
    add_text(&writer, "_");
    add_label(&writer, task);
    add_text(&writer, ".csv");
    return writer.ok ? KG_OK : KG_ERR_SIZE;
}
