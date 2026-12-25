/**
 * @file movement_file.c
 * @brief The text file of a movement (see kg/movement.h).
 *
 * One "key value" per line in a fixed order, then the table of the repetition, then
 * "end". Files come from anybody, so nothing is accepted that kg_movement_write()
 * would not have written, except for "\r\n" and a byte order mark.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <string.h>

#include "movement_internal.h"
#include "text.h"

#define FORMAT_VERSION 1
#define COLUMNS (KG_POSE_FIELDS + 2)
#define COLUMN_NAMES                                                                      \
    "trunk head hip_l hip_r knee_l knee_r ankle_l ankle_r shoulder_l shoulder_r elbow_l " \
    "elbow_r tolerance_l tolerance_r"

static const char *const kind_names[] = { "cyclic", "hold", "single" };
static const char *const legs_names[] = { "both", "left", "right" };
static const char *const knee_names[] = { "encoder", "camera" };
static const char *const body_names[] = { "knees", "camera" };
static const char *const seen_names[] = { "none", "left", "right", "both" };

/* ------------------------------------------------------------------- writing */

typedef struct {
    char *out;
    size_t capacity;
    size_t length;
    bool full;
} writer_t;

static void put(writer_t *writer, const char *text, size_t length)
{
    if (writer->full || writer->capacity - writer->length <= length) { /* one for the NUL */
        writer->full = true;
        return;
    }
    memcpy(writer->out + writer->length, text, length);
    writer->length += length;
}

static void put_text(writer_t *writer, const char *text)
{
    put(writer, text, strlen(text));
}

static void put_line(writer_t *writer, const char *key, const char *value)
{
    put_text(writer, key);
    put_text(writer, " ");
    put_text(writer, value);
    put_text(writer, "\n");
}

static void put_number(writer_t *writer, double value, int decimals)
{
    char text[64];
    size_t length;

    if (isnan(value)) {
        put_text(writer, "-");
        return;
    }
    length = kg_format_f(value, decimals, text, sizeof(text));
    if (decimals > 0) { /* 12.50 -> 12.5, 3.00 -> 3 */
        while (text[length - 1] == '0') {
            length--;
        }
        if (text[length - 1] == '.') {
            length--;
        }
    }
    if (length == 2 && text[0] == '-' && text[1] == '0') {
        put_text(writer, "0");
        return;
    }
    put(writer, text, length);
}

static void put_number_line(writer_t *writer, const char *key, double value, int decimals)
{
    put_text(writer, key);
    put_text(writer, " ");
    put_number(writer, value, decimals);
    put_text(writer, "\n");
}

/** A text on one line: "\n" and "\\" for a line break and a backslash. */
static void put_escaped(writer_t *writer, const char *key, const char *text)
{
    put_text(writer, key);
    if (*text != '\0') {
        put_text(writer, " ");
    }
    for (; *text != '\0'; text++) {
        if (*text == '\n') {
            put_text(writer, "\\n");
        } else if (*text == '\\') {
            put_text(writer, "\\\\");
        } else {
            put(writer, text, 1);
        }
    }
    put_text(writer, "\n");
}

kg_status_t kg_movement_write(const kg_movement_t *movement, char *out, size_t capacity,
                              size_t *length)
{
    writer_t writer = { out, capacity, 0, false };
    kg_status_t status;

    if (movement == NULL || out == NULL || length == NULL || capacity == 0) {
        return KG_ERR_ARGUMENT;
    }
    status = kg_movement_check(movement);
    if (status != KG_OK) {
        return status;
    }
    put_number_line(&writer, "kgmove", FORMAT_VERSION, 0);
    put_line(&writer, "id", movement->id);
    put_number_line(&writer, "version", movement->version, 0);
    put_escaped(&writer, "name", movement->name);
    put_escaped(&writer, "description", movement->description);
    put_number_line(&writer, "created", (double)movement->created_s, 0);
    put_line(&writer, "kind", kind_names[movement->kind]);
    put_line(&writer, "legs", legs_names[movement->legs]);
    put_line(&writer, "knees", knee_names[movement->knee_source]);
    put_line(&writer, "body", body_names[movement->pose_from_camera]);
    put_line(&writer, "seen", seen_names[(movement->leg_seen[KG_LEFT] ? 1 : 0)
                                         + (movement->leg_seen[KG_RIGHT] ? 2 : 0)]);
    put_number_line(&writer, "repetitions", movement->target_repetitions, 0);
    put_number_line(&writer, "recorded", movement->recorded_repetitions, 0);
    put_number_line(&writer, "duration", movement->duration_s, 3);
    put_number_line(&writer, "hold", movement->target_hold_s, 3);
    put_number_line(&writer, "rest_l", movement->rest_deg[KG_LEFT], 2);
    put_number_line(&writer, "rest_r", movement->rest_deg[KG_RIGHT], 2);
    put_number_line(&writer, "points", KG_POINTS, 0);
    put_line(&writer, "columns", COLUMN_NAMES);
    for (int i = 0; i < KG_POINTS; i++) {
        double value[COLUMNS];

        kg_pose_to_array(&movement->pose[i], value);
        value[KG_POSE_FIELDS] = movement->tolerance_deg[KG_LEFT][i];
        value[KG_POSE_FIELDS + 1] = movement->tolerance_deg[KG_RIGHT][i];
        for (int k = 0; k < COLUMNS; k++) {
            put_text(&writer, k == 0 ? "" : " ");
            put_number(&writer, value[k], 2);
        }
        put_text(&writer, "\n");
    }
    put_text(&writer, "end\n");
    if (writer.full || writer.length > KG_MOVEMENT_FILE_CAPACITY) {
        return KG_ERR_SIZE;
    }
    out[writer.length] = '\0';
    *length = writer.length;
    return KG_OK;
}

/* ------------------------------------------------------------------- reading */

typedef struct {
    const char *next;
    size_t left;
} reader_t;

/** The next line without its end; false if the line feed is missing. */
static bool take_line(reader_t *reader, kg_span_t *line)
{
    const char *end = reader->left > 0 ? memchr(reader->next, '\n', reader->left) : NULL;

    if (end == NULL) {
        return false;
    }
    line->start = reader->next;
    line->length = (size_t)(end - reader->next);
    reader->left -= line->length + 1;
    reader->next = end + 1;
    if (line->length > 0 && line->start[line->length - 1] == '\r') {
        line->length--;
    }
    return true;
}

static bool equals(kg_span_t text, const char *expected)
{
    return text.length == strlen(expected) && memcmp(text.start, expected, text.length) == 0;
}

/** The value of a line that must have this key; the value may be empty. */
static bool take_value(reader_t *reader, const char *key, kg_span_t *value)
{
    const size_t length = strlen(key);

    if (!take_line(reader, value) || value->length < length
        || memcmp(value->start, key, length) != 0) {
        return false;
    }
    value->start += length;
    value->length -= length;
    if (value->length == 0) {
        return true;
    }
    if (value->start[0] != ' ') {
        return false;
    }
    value->start++;
    value->length--;
    return true;
}

/** A plain number without exponent and spaces, or "-" for unknown. */
static bool parse_number(kg_span_t text, bool may_be_unknown, double *out)
{
    if (may_be_unknown && equals(text, "-")) {
        *out = NAN;
        return true;
    }
    for (size_t i = 0; i < text.length; i++) {
        const char c = text.start[i];

        if (!((c >= '0' && c <= '9') || c == '.' || c == '-')) {
            return false;
        }
    }
    return kg_parse_double(text, out);
}

static bool take_number(reader_t *reader, const char *key, bool may_be_unknown, double *out)
{
    kg_span_t value;

    return take_value(reader, key, &value) && parse_number(value, may_be_unknown, out);
}

/** A whole number 0 .. @p highest, which a double holds exactly. */
static bool take_whole(reader_t *reader, const char *key, double highest, int64_t *out)
{
    double value;

    if (!take_number(reader, key, false, &value) || !(value >= 0.0 && value <= highest)
        || value != floor(value)) {
        return false;
    }
    *out = (int64_t)value;
    return true;
}

static bool take_name(reader_t *reader, const char *key, const char *const *names, int count,
                      int *out)
{
    kg_span_t value;

    if (!take_value(reader, key, &value)) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        if (equals(value, names[i])) {
            *out = i;
            return true;
        }
    }
    return false;
}

/** kg_movement_check() looks at the characters. */
static bool take_text(reader_t *reader, const char *key, char *out, size_t capacity)
{
    kg_span_t value;
    size_t length = 0;

    if (!take_value(reader, key, &value)) {
        return false;
    }
    for (size_t i = 0; i < value.length; i++) {
        char c = value.start[i];

        if (c == '\0' || length + 1 >= capacity) {
            return false;
        }
        if (c == '\\') {
            i++;
            if (i == value.length || (value.start[i] != 'n' && value.start[i] != '\\')) {
                return false;
            }
            c = value.start[i] == 'n' ? '\n' : '\\';
        }
        out[length++] = c;
    }
    out[length] = '\0';
    return true;
}

static bool take_point(reader_t *reader, kg_movement_t *movement, int point)
{
    kg_span_t line;
    double value[COLUMNS];
    size_t start = 0;
    int count = 0;

    if (!take_line(reader, &line)) {
        return false;
    }
    for (size_t i = 0; i <= line.length; i++) {
        if (i < line.length && line.start[i] != ' ') {
            continue;
        }
        if (count == COLUMNS
            || !parse_number((kg_span_t){ line.start + start, i - start }, false,
                             &value[count])) {
            return false;
        }
        count++;
        start = i + 1;
    }
    if (count != COLUMNS) {
        return false;
    }
    movement->pose[point] = kg_pose_from_array(value);
    movement->tolerance_deg[KG_LEFT][point] = value[KG_POSE_FIELDS];
    movement->tolerance_deg[KG_RIGHT][point] = value[KG_POSE_FIELDS + 1];
    return true;
}

static bool take_head(reader_t *reader, kg_movement_t *movement)
{
    int64_t version;
    int64_t target;
    int64_t recorded;
    int64_t points;
    int kind;
    int legs;
    int knees;
    int body;
    int seen;
    kg_span_t columns;

    if (!take_text(reader, "id", movement->id, sizeof(movement->id))
        || !take_whole(reader, "version", INT32_MAX, &version)
        || !take_text(reader, "name", movement->name, sizeof(movement->name))
        || !take_text(reader, "description", movement->description,
                      sizeof(movement->description))
        || !take_whole(reader, "created", 1e12, &movement->created_s)
        || !take_name(reader, "kind", kind_names, 3, &kind)
        || !take_name(reader, "legs", legs_names, 3, &legs)
        || !take_name(reader, "knees", knee_names, 2, &knees)
        || !take_name(reader, "body", body_names, 2, &body)
        || !take_name(reader, "seen", seen_names, 4, &seen)
        || !take_whole(reader, "repetitions", KG_MOVEMENT_MAX_REPETITIONS, &target)
        || !take_whole(reader, "recorded", KG_MOVEMENT_MAX_REPETITIONS, &recorded)
        || !take_number(reader, "duration", false, &movement->duration_s)
        || !take_number(reader, "hold", false, &movement->target_hold_s)
        || !take_number(reader, "rest_l", true, &movement->rest_deg[KG_LEFT])
        || !take_number(reader, "rest_r", true, &movement->rest_deg[KG_RIGHT])
        || !take_whole(reader, "points", KG_POINTS, &points) || points != KG_POINTS
        || !take_value(reader, "columns", &columns) || !equals(columns, COLUMN_NAMES)) {
        return false;
    }
    movement->version = (uint32_t)version;
    movement->kind = (kg_movement_kind_t)kind;
    movement->legs = (kg_movement_legs_t)legs;
    movement->knee_source = (kg_knee_source_t)knees;
    movement->pose_from_camera = body == 1;
    movement->leg_seen[KG_LEFT] = (seen & 1) != 0;
    movement->leg_seen[KG_RIGHT] = (seen & 2) != 0;
    movement->target_repetitions = (int)target;
    movement->recorded_repetitions = (int)recorded;
    return true;
}

kg_status_t kg_movement_read(const char *text, size_t length, kg_movement_t *out)
{
    reader_t reader = { text, length };
    kg_movement_t movement;
    int64_t format;
    kg_span_t line;
    kg_status_t status;

    if (text == NULL || out == NULL) {
        return KG_ERR_ARGUMENT;
    }
    if (length > KG_MOVEMENT_FILE_CAPACITY) {
        return KG_ERR_SIZE;
    }
    if (length >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
        reader.next += 3;
        reader.left -= 3;
    }
    memset(&movement, 0, sizeof(movement));
    if (!take_whole(&reader, "kgmove", INT32_MAX, &format) || format != FORMAT_VERSION
        || !take_head(&reader, &movement)) {
        return KG_ERR_FORMAT;
    }
    for (int i = 0; i < KG_POINTS; i++) {
        if (!take_point(&reader, &movement, i)) {
            return KG_ERR_FORMAT;
        }
    }
    if (!take_line(&reader, &line) || !equals(line, "end") || reader.left != 0) {
        return KG_ERR_FORMAT;
    }
    status = kg_movement_check(&movement);
    if (status == KG_OK) {
        *out = movement;
    }
    return status;
}
