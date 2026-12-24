/**
 * @file commands.c
 * @brief Host to firmware control commands (see kg/commands.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/commands.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "kg/telemetry_packet.h"
#include "text.h"

static bool in_range(int32_t value, int32_t low, int32_t high)
{
    return value >= low && value <= high;
}

static bool ratio_in_range(double ratio)
{
    return ratio >= KG_RATIO_MIN && ratio <= KG_RATIO_MAX; /* false for NaN */
}

static bool is_direction(int32_t value)
{
    return value == 1 || value == -1;
}

/** Turns snprintf()'s result into a status. */
static kg_status_t written(int length, size_t capacity)
{
    return length >= 0 && (size_t)length < capacity ? KG_OK : KG_ERR_SIZE;
}

/* ---------------------------------------------------------------- builders */

static kg_status_t build_integer(char letter, int32_t value, char *out, size_t capacity)
{
    return written(snprintf(out, capacity, "%c%" PRId32 "\n", letter, value), capacity);
}

kg_status_t kg_command_build_rate(int32_t hz, char *out, size_t capacity)
{
    if (!in_range(hz, KG_RATE_MIN_HZ, KG_RATE_MAX_HZ)) {
        return KG_ERR_RANGE;
    }
    return build_integer(CFG_RATE, hz, out, capacity);
}

kg_status_t kg_command_build_filter(int32_t nanoseconds, char *out, size_t capacity)
{
    if (!in_range(nanoseconds, KG_FILTER_MIN_NS, KG_FILTER_MAX_NS)) {
        return KG_ERR_RANGE;
    }
    return build_integer(CFG_FILTER, nanoseconds, out, capacity);
}

kg_status_t kg_command_build_ratio(double knee_per_encoder, char *out, size_t capacity)
{
    char number[KG_COMMAND_MAX];

    if (!ratio_in_range(knee_per_encoder)) {
        return KG_ERR_RANGE;
    }
    if (kg_format_g(knee_per_encoder, 6, number, sizeof(number)) == 0) {
        return KG_ERR_SIZE;
    }
    return written(snprintf(out, capacity, "%c%s\n", CFG_RATIO, number), capacity);
}

kg_status_t kg_command_build_direction(int32_t left, int32_t right, char *out, size_t capacity)
{
    if (!is_direction(left) || !is_direction(right)) {
        return KG_ERR_RANGE;
    }
    return written(snprintf(out, capacity, "%c%" PRId32 ",%" PRId32 "\n", CFG_DIRECTION,
                            left, right), capacity);
}

kg_status_t kg_command_build_clamp(bool enabled, char *out, size_t capacity)
{
    return build_integer(CFG_CLAMP, enabled ? 1 : 0, out, capacity);
}

/* ------------------------------------------------------------------ parser */

static kg_status_t parse_integer(kg_span_t text, int32_t low, int32_t high, int32_t *out)
{
    if (!kg_parse_i32(text, out)) {
        return KG_ERR_FORMAT;
    }
    return in_range(*out, low, high) ? KG_OK : KG_ERR_RANGE;
}

static kg_status_t parse_direction(kg_span_t text, kg_command_t *out)
{
    const char *comma = memchr(text.start, ',', text.length);
    kg_span_t left;
    kg_span_t right;

    if (comma == NULL) {
        return KG_ERR_FORMAT;
    }
    left.start = text.start;
    left.length = (size_t)(comma - text.start);
    right.start = comma + 1;
    right.length = text.length - left.length - 1;
    if (!kg_parse_i32(left, &out->left) || !kg_parse_i32(right, &out->right)) {
        return KG_ERR_FORMAT;
    }
    return is_direction(out->left) && is_direction(out->right) ? KG_OK : KG_ERR_RANGE;
}

kg_status_t kg_command_parse(const char *line, kg_command_t *out)
{
    kg_span_t text;

    if (line == NULL || out == NULL) {
        return KG_ERR_ARGUMENT;
    }
    memset(out, 0, sizeof(*out));
    text.start = line;
    text.length = strlen(line);
    text = kg_trim(text);
    if (text.length == 0) {
        return KG_ERR_FORMAT;
    }
    out->letter = text.start[0];
    if (out->letter >= 'a' && out->letter <= 'z') {
        out->letter = (char)(out->letter - 'a' + 'A');
    }
    text.start++;
    text.length--;
    text = kg_trim(text);

    switch (out->letter) {
        case CMD_ZERO:
        case CMD_START:
        case CMD_PAUSE:
            return text.length == 0 ? KG_OK : KG_ERR_FORMAT;
        case CFG_RATE:
            return parse_integer(text, KG_RATE_MIN_HZ, KG_RATE_MAX_HZ, &out->value);
        case CFG_FILTER:
            return parse_integer(text, KG_FILTER_MIN_NS, KG_FILTER_MAX_NS, &out->value);
        case CFG_RATIO:
            if (!kg_parse_double(text, &out->ratio)) {
                return KG_ERR_FORMAT;
            }
            return ratio_in_range(out->ratio) ? KG_OK : KG_ERR_RANGE;
        case CFG_DIRECTION:
            return parse_direction(text, out);
        case CFG_CLAMP:
            if (text.length != 1 || (text.start[0] != '0' && text.start[0] != '1')) {
                return KG_ERR_FORMAT;
            }
            out->value = text.start[0] - '0';
            return KG_OK;
        default:
            return KG_ERR_FORMAT;
    }
}

/* ------------------------------------------------------------- description */

/** Appends @p text if it and the final NUL fit. */
static bool append(char *out, size_t capacity, size_t *length, const char *text)
{
    size_t count = strlen(text);

    if (*length + count >= capacity) {
        return false;
    }
    memcpy(out + *length, text, count + 1);
    *length += count;
    return true;
}

/** "unknown command '...'", with control characters written as escapes. */
static kg_status_t describe_unknown(const char *line, char *out, size_t capacity)
{
    kg_span_t text = { line, strlen(line) };
    const char *quote;
    size_t length = 0;
    bool fits;

    text = kg_trim(text);
    quote = memchr(text.start, '\'', text.length) != NULL
            && memchr(text.start, '"', text.length) == NULL ? "\"" : "'";
    if (capacity == 0) {
        return KG_ERR_SIZE;
    }
    out[0] = '\0';
    fits = append(out, capacity, &length, "unknown command ") && append(out, capacity, &length, quote);
    for (size_t i = 0; fits && i < text.length; i++) {
        unsigned char c = (unsigned char)text.start[i];
        char piece[8] = { (char)c, '\0' };

        if (c == '\\' || c == (unsigned char)quote[0]) {
            snprintf(piece, sizeof(piece), "\\%c", c);
        } else if (c == '\n' || c == '\r' || c == '\t') {
            snprintf(piece, sizeof(piece), "\\%c", c == '\n' ? 'n' : c == '\r' ? 'r' : 't');
        } else if (c < 0x20 || c == 0x7F) {
            snprintf(piece, sizeof(piece), "\\x%02x", c);
        }
        fits = append(out, capacity, &length, piece);
    }
    return fits && append(out, capacity, &length, quote) ? KG_OK : KG_ERR_SIZE;
}

kg_status_t kg_command_describe(const char *line, char *out, size_t capacity)
{
    kg_command_t command;
    char number[KG_COMMAND_MAX];
    int length;

    if (line == NULL || out == NULL) {
        return KG_ERR_ARGUMENT;
    }
    if (kg_command_parse(line, &command) != KG_OK) {
        return describe_unknown(line, out, capacity);
    }
    switch (command.letter) {
        case CMD_ZERO:
            length = snprintf(out, capacity, "zero both knees");
            break;
        case CMD_START:
            length = snprintf(out, capacity, "start streaming");
            break;
        case CMD_PAUSE:
            length = snprintf(out, capacity, "pause streaming");
            break;
        case CFG_RATE:
            length = snprintf(out, capacity, "stream rate %" PRId32 " Hz", command.value);
            break;
        case CFG_FILTER:
            length = command.value != 0
                     ? snprintf(out, capacity, "glitch filter %" PRId32 " ns", command.value)
                     : snprintf(out, capacity, "glitch filter off");
            break;
        case CFG_RATIO:
            kg_format_g(command.ratio, 6, number, sizeof(number));
            length = snprintf(out, capacity, "brace ratio %sx", number);
            break;
        case CFG_DIRECTION:
            length = snprintf(out, capacity, "direction left %+" PRId32 ", right %+" PRId32,
                              command.left, command.right);
            break;
        default: /* CFG_CLAMP, the only letter left */
            length = snprintf(out, capacity, "angle clamping %s", command.value ? "on" : "off");
            break;
    }
    return written(length, capacity);
}
