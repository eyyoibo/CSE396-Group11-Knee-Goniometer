/**
 * @file movement.c
 * @brief The template of a movement: access, limits, example (see kg/movement.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <string.h>

#include "kg/vec3.h"
#include "movement_internal.h"
#include "text.h"

#define PI 3.14159265358979323846
#define MAX_ANGLE_DEG 180.0
#define MIN_FILE_RANGE_DEG 10.0
#define MAX_DURATION_S 60.0

/* ------------------------------------------------------------------ helpers */

void kg_pose_to_array(const kg_side_angles_t *pose, double out[KG_POSE_FIELDS])
{
    out[0] = pose->trunk;
    out[1] = pose->head;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        out[2 + s] = pose->hip[s];
        out[4 + s] = pose->knee[s];
        out[6 + s] = pose->ankle[s];
        out[8 + s] = pose->shoulder[s];
        out[10 + s] = pose->elbow[s];
    }
}

kg_side_angles_t kg_pose_from_array(const double in[KG_POSE_FIELDS])
{
    kg_side_angles_t pose = { 0 };

    pose.trunk = in[0];
    pose.head = in[1];
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        pose.hip[s] = in[2 + s];
        pose.knee[s] = in[4 + s];
        pose.ankle[s] = in[6 + s];
        pose.shoulder[s] = in[8 + s];
        pose.elbow[s] = in[10 + s];
    }
    return pose;
}

bool kg_pose_is_finite(const kg_side_angles_t *pose)
{
    double value[KG_POSE_FIELDS];

    kg_pose_to_array(pose, value);
    for (int i = 0; i < KG_POSE_FIELDS; i++) {
        if (!isfinite(value[i])) {
            return false;
        }
    }
    return true;
}

double kg_split_rise(double peak)
{
    return fmax(KG_ENTER, 0.4 * peak);
}

double kg_mix(double a, double b, double weight)
{
    return a + (b - a) * weight;
}

double kg_median(double *values, int count)
{
    if (count <= 0) {
        return NAN;
    }
    for (int i = 1; i < count; i++) {
        const double value = values[i];
        int j = i;

        for (; j > 0 && values[j - 1] > value; j--) {
            values[j] = values[j - 1];
        }
        values[j] = value;
    }
    return count % 2 == 1 ? values[count / 2]
                          : 0.5 * (values[count / 2 - 1] + values[count / 2]);
}

double kg_curve_at(const double *curve, int count, double position)
{
    int i;

    if (!(position > 0.0)) {
        return curve[0];
    }
    if (position >= count - 1) {
        return curve[count - 1];
    }
    i = (int)position;
    return kg_mix(curve[i], curve[i + 1], position - i);
}

/* -------------------------------------------------------------------- access */

bool kg_movement_measures(const kg_movement_t *movement, kg_side_t side)
{
    if (side == KG_LEFT) {
        return movement->legs != KG_LEGS_RIGHT;
    }
    return side == KG_RIGHT && movement->legs != KG_LEGS_LEFT;
}

kg_movement_range_t kg_movement_range(const kg_movement_t *movement, kg_side_t side)
{
    kg_movement_range_t range = { NAN, NAN, NAN };

    if (side != KG_LEFT && side != KG_RIGHT) {
        return range;
    }
    for (int i = 0; i < KG_POINTS; i++) {
        range.low = fmin(range.low, movement->pose[i].knee[side]);
        range.high = fmax(range.high, movement->pose[i].knee[side]);
    }
    range.rom = range.high - range.low;
    return range;
}

kg_side_angles_t kg_movement_pose_at(const kg_movement_t *movement, double fraction)
{
    const double position = isfinite(fraction)
                                ? kg_clamp(fraction, 0.0, 1.0) * (KG_POINTS - 1) : 0.0;
    int i = (int)position;
    double a[KG_POSE_FIELDS];
    double b[KG_POSE_FIELDS];

    if (i > KG_POINTS - 2) {
        i = KG_POINTS - 2;
    }
    kg_pose_to_array(&movement->pose[i], a);
    kg_pose_to_array(&movement->pose[i + 1], b);
    for (int k = 0; k < KG_POSE_FIELDS; k++) {
        a[k] = kg_mix(a[k], b[k], position - i);
    }
    return kg_pose_from_array(a);
}

void kg_movement_curve(const kg_movement_t *movement, double out[KG_POINTS])
{
    for (int i = 0; i < KG_POINTS; i++) {
        double sum = 0.0;
        int count = 0;

        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            if (kg_movement_measures(movement, (kg_side_t)s)) {
                const double rest = movement->rest_deg[s];

                sum += movement->pose[i].knee[s] - (isfinite(rest) ? rest : 0.0);
                count++;
            }
        }
        out[i] = sum / count;
    }
}

/* --------------------------------------------------------------------- texts */

/** Length of the valid UTF-8 character at @p text, 0 if there is none. */
static size_t utf8_length(const unsigned char *text, size_t left)
{
    static const uint32_t smallest[5] = { 0, 0, 0x80, 0x800, 0x10000 };
    size_t length;
    uint32_t code;

    if (text[0] < 0x80) {
        return 1;
    }
    if ((text[0] & 0xE0) == 0xC0) {
        length = 2;
        code = text[0] & 0x1Fu;
    } else if ((text[0] & 0xF0) == 0xE0) {
        length = 3;
        code = text[0] & 0x0Fu;
    } else if ((text[0] & 0xF8) == 0xF0) {
        length = 4;
        code = text[0] & 0x07u;
    } else {
        return 0;
    }
    if (length > left) {
        return 0;
    }
    for (size_t i = 1; i < length; i++) {
        if ((text[i] & 0xC0) != 0x80) {
            return 0;
        }
        code = code << 6 | (text[i] & 0x3Fu);
    }
    if (code < smallest[length] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)
        || (code >= 0x80 && code < 0xA0)) {
        return 0;
    }
    return length;
}

static bool text_ok(const char *text, size_t length, bool line_breaks)
{
    for (size_t i = 0; i < length;) {
        const unsigned char c = (unsigned char)text[i];
        const size_t step = utf8_length((const unsigned char *)text + i, length - i);

        if (step == 0 || c == 0x7F || (c < 0x20 && !(c == '\n' && line_breaks))) {
            return false;
        }
        i += step;
    }
    return true;
}

/** Length of a text in an array; the capacity if the NUL is missing. */
static size_t text_length(const char *text, size_t capacity)
{
    const char *end = memchr(text, '\0', capacity);

    return end != NULL ? (size_t)(end - text) : capacity;
}

kg_status_t kg_movement_set_text(kg_movement_t *movement, const char *name,
                                 const char *description)
{
    kg_span_t title;
    kg_span_t body;

    if (movement == NULL || name == NULL) {
        return KG_ERR_ARGUMENT;
    }
    if (description == NULL) {
        description = "";
    }
    title = kg_trim((kg_span_t){ name, strlen(name) });
    body = kg_trim((kg_span_t){ description, strlen(description) });
    if (title.length == 0 || title.length >= sizeof(movement->name)
        || body.length >= sizeof(movement->description)) {
        return KG_ERR_SIZE;
    }
    if (!text_ok(title.start, title.length, false) || !text_ok(body.start, body.length, true)) {
        return KG_ERR_FORMAT;
    }
    /* memmove: the caller may pass the texts of the movement itself. */
    memmove(movement->name, title.start, title.length);
    memset(movement->name + title.length, 0, sizeof(movement->name) - title.length);
    memmove(movement->description, body.start, body.length);
    memset(movement->description + body.length, 0,
           sizeof(movement->description) - body.length);
    return KG_OK;
}

bool kg_movement_id_ok(const char *id)
{
    const size_t length = text_length(id, KG_MOVEMENT_ID_CAPACITY);

    if (length == 0 || length >= KG_MOVEMENT_ID_CAPACITY) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        const char c = id[i];

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
              || c == '-')) {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------- limits */

static bool inside(double value, double low, double high)
{
    return value >= low && value <= high; /* false for NaN */
}

static kg_status_t check_texts(const kg_movement_t *movement)
{
    const size_t name = text_length(movement->name, sizeof(movement->name));
    const size_t description = text_length(movement->description, sizeof(movement->description));

    if (!kg_movement_id_ok(movement->id) || name == sizeof(movement->name)
        || description == sizeof(movement->description) || !text_ok(movement->name, name, false)
        || !text_ok(movement->description, description, true)) {
        return KG_ERR_FORMAT;
    }
    return kg_trim((kg_span_t){ movement->name, name }).length == 0 ? KG_ERR_FORMAT : KG_OK;
}

static bool check_points(const kg_movement_t *movement)
{
    for (int i = 0; i < KG_POINTS; i++) {
        double value[KG_POSE_FIELDS];

        kg_pose_to_array(&movement->pose[i], value);
        for (int k = 0; k < KG_POSE_FIELDS; k++) {
            if (!inside(value[k], -MAX_ANGLE_DEG, MAX_ANGLE_DEG)) {
                return false;
            }
        }
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            if (!inside(movement->tolerance_deg[s][i], KG_MOVEMENT_MIN_TOLERANCE_DEG,
                        KG_MOVEMENT_MAX_TOLERANCE_DEG)) {
                return false;
            }
        }
    }
    return true;
}

/** A movement that does not move cannot be scored. */
static bool check_motion(const kg_movement_t *movement)
{
    double curve[KG_POINTS];
    double furthest = 0.0;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double rest = movement->rest_deg[s];

        if (isnan(rest) ? movement->kind != KG_MOVEMENT_HOLD
                              && kg_movement_measures(movement, (kg_side_t)s)
                        : !inside(rest, -MAX_ANGLE_DEG, MAX_ANGLE_DEG)) {
            return false;
        }
    }
    if (movement->kind == KG_MOVEMENT_HOLD) {
        return inside(movement->target_hold_s, 1.0, KG_MOVEMENT_MAX_HOLD_S)
               && inside(movement->duration_s, 1.0, KG_MOVEMENT_MAX_HOLD_S);
    }
    kg_movement_curve(movement, curve);
    for (int i = 0; i < KG_POINTS; i++) {
        furthest = fmax(furthest, fabs(curve[i] - curve[0]));
    }
    if (movement->kind == KG_MOVEMENT_SINGLE) {
        furthest = fabs(curve[KG_POINTS - 1] - curve[0]);
    }
    return furthest >= MIN_FILE_RANGE_DEG && movement->target_hold_s == 0.0
           && inside(movement->duration_s, 0.3, MAX_DURATION_S);
}

kg_status_t kg_movement_check(const kg_movement_t *movement)
{
    kg_status_t status;

    if (movement == NULL) {
        return KG_ERR_ARGUMENT;
    }
    status = check_texts(movement);
    if (status != KG_OK) {
        return status;
    }
    if (movement->version < 1 || movement->version > INT32_MAX || movement->created_s < 0
        || movement->created_s > INT64_C(253402300799) /* year 9999 */
        || movement->kind < KG_MOVEMENT_CYCLIC || movement->kind > KG_MOVEMENT_SINGLE
        || movement->legs < KG_LEGS_BOTH || movement->legs > KG_LEGS_RIGHT
        || (movement->knee_source != KG_KNEE_ENCODER && movement->knee_source != KG_KNEE_CAMERA)
        || (!movement->pose_from_camera
            && (movement->leg_seen[KG_LEFT] || movement->leg_seen[KG_RIGHT]))
        || movement->target_repetitions < 1
        || movement->target_repetitions > KG_MOVEMENT_MAX_REPETITIONS
        || movement->recorded_repetitions < 0
        || movement->recorded_repetitions > KG_MOVEMENT_MAX_REPETITIONS
        || !check_points(movement) || !check_motion(movement)) {
        return KG_ERR_RANGE;
    }
    return KG_OK;
}

/* ------------------------------------------------------------------- example */

void kg_movement_example(kg_movement_t *out)
{
    static const char id[] = "00000000-0000-4000-8000-000000000001";

    memset(out, 0, sizeof(*out));
    memcpy(out->id, id, sizeof(id));
    out->version = 1;
    kg_movement_set_text(out, "Example: squat",
                         "Example made by the program, not recorded from a person.\n"
                         "Stand with your feet as wide as your shoulders. Bend both knees evenly "
                         "until your thighs are almost level, then stand up straight again.");
    out->kind = KG_MOVEMENT_CYCLIC;
    out->legs = KG_LEGS_BOTH;
    out->knee_source = KG_KNEE_ENCODER;
    out->target_repetitions = 5;
    out->duration_s = 3.0;
    for (int i = 0; i < KG_POINTS; i++) {
        const double knee = 45.0 * (1.0 - cos(2.0 * PI * i / (KG_POINTS - 1)));
        const double both[2] = { knee, knee };

        out->pose[i] = kg_side_pose_from_knees(both, false);
        out->tolerance_deg[KG_LEFT][i] = 7.0;
        out->tolerance_deg[KG_RIGHT][i] = 7.0;
    }
}
