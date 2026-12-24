/**
 * @file json_reader.c
 * @brief Minimal JSON reader, see json_reader.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "json_reader.h"

#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "tool_util.h"

#define MAX_DEPTH 64

static const char *skip_blanks(const char *p)
{
    return p + strspn(p, " \t\r\n");
}

/** End of the string starting at the quote @p p, or NULL. */
static const char *skip_string(const char *p)
{
    for (p++; *p != '"'; p++) {
        if ((unsigned char)*p < 0x20) {
            return NULL;
        }
        if (*p != '\\') {
            continue;
        }
        p++;
        if (*p == 'u') {
            for (int i = 0; i < 4; i++) {
                p++;
                if (!isxdigit((unsigned char)*p)) {
                    return NULL;
                }
            }
        } else if (*p == '\0' || strchr("\"\\/bfnrt", *p) == NULL) {
            return NULL;
        }
    }
    return p + 1;
}

static const char *skip_digits(const char *p)
{
    const size_t n = strspn(p, "0123456789");
    return n > 0 ? p + n : NULL;
}

static const char *skip_number(const char *p)
{
    p += *p == '-';
    p = *p == '0' ? p + 1 : skip_digits(p);
    if (p != NULL && *p == '.') {
        p = skip_digits(p + 1);
    }
    if (p != NULL && (*p == 'e' || *p == 'E')) {
        p++;
        p = skip_digits(p + (*p == '+' || *p == '-'));
    }
    return p;
}

static const char *skip_value(const char *p, int depth);

/** End of the object or array starting at @p p, or NULL. */
static const char *skip_container(const char *p, int depth)
{
    const bool object = *p == '{';
    const char close = object ? '}' : ']';

    p = skip_blanks(p + 1);
    if (*p == close) {
        return p + 1;
    }
    for (;;) {
        if (object) {
            p = *p == '"' ? skip_string(p) : NULL;
            p = p ? skip_blanks(p) : NULL;
            if (p == NULL || *p != ':') {
                return NULL;
            }
            p = skip_blanks(p + 1);
        }
        p = skip_value(p, depth + 1);
        if (p == NULL) {
            return NULL;
        }
        p = skip_blanks(p);
        if (*p == close) {
            return p + 1;
        }
        if (*p != ',') {
            return NULL;
        }
        p = skip_blanks(p + 1);
    }
}

/** End of the value starting at @p p, or NULL if it is not valid. */
static const char *skip_value(const char *p, int depth)
{
    static const char *const words[] = { "null", "false", "true" };
    if (*p == '{' || *p == '[') {
        return depth < MAX_DEPTH ? skip_container(p, depth) : NULL;
    }
    if (*p == '"') {
        return skip_string(p);
    }
    for (int i = 0; i < 3; i++) {
        if (strncmp(p, words[i], strlen(words[i])) == 0) {
            return p + strlen(words[i]);
        }
    }
    return skip_number(p);
}

bool json_is_object(const char *json)
{
    const char *p = skip_blanks(json);
    p = *p == '{' ? skip_value(p, 0) : NULL;
    return p != NULL && *skip_blanks(p) == '\0';
}

static unsigned long hex4(const char *p)
{
    char digits[5] = { p[0], p[1], p[2], p[3], '\0' };
    return strtoul(digits, NULL, 16);
}

static char *put_utf8(char *out, unsigned long c)
{
    if (c < 0x80) {
        *out++ = (char)c;
    } else if (c < 0x800) {
        *out++ = (char)(0xC0 | c >> 6);
        *out++ = (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        *out++ = (char)(0xE0 | c >> 12);
        *out++ = (char)(0x80 | (c >> 6 & 0x3F));
        *out++ = (char)(0x80 | (c & 0x3F));
    } else {
        *out++ = (char)(0xF0 | c >> 18);
        *out++ = (char)(0x80 | (c >> 12 & 0x3F));
        *out++ = (char)(0x80 | (c >> 6 & 0x3F));
        *out++ = (char)(0x80 | (c & 0x3F));
    }
    return out;
}

/** The string starting at the quote @p p with its escapes resolved. */
static char *decode_string(const char *p)
{
    static const char codes[] = "bfnrt", values[] = "\b\f\n\r\t";
    char *text = tool_alloc((size_t)(skip_string(p) - p) + 1, 1), *out = text;
    for (p++; *p != '"'; p++) {
        if (*p != '\\') {
            *out++ = *p;
            continue;
        }
        p++;
        const char *code = strchr(codes, *p);
        if (*p == 'u') {
            unsigned long c = hex4(p + 1);
            p += 4;
            if (c >= 0xD800 && c < 0xDC00 && p[1] == '\\' && p[2] == 'u') {
                const unsigned long low = hex4(p + 3);
                if (low >= 0xDC00 && low < 0xE000) { /* surrogate pair */
                    c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                    p += 6;
                }
            }
            out = put_utf8(out, c);
        } else {
            *out++ = code != NULL ? values[code - codes] : *p;
        }
    }
    *out = '\0';
    return text;
}

static json_value read_value(const char *p)
{
    json_value v = { JSON_CONTAINER, 0.0, NULL };
    if (*p == '"') {
        v.type = JSON_STRING;
        v.text = decode_string(p);
    } else if (*p == 'n') {
        v.type = JSON_NULL;
    } else if (*p == 'f') {
        v.type = JSON_FALSE;
    } else if (*p == 't') {
        v.type = JSON_TRUE;
    } else if (*p != '{' && *p != '[') {
        const size_t n = (size_t)(skip_number(p) - p);
        v.type = JSON_NUMBER;
        v.text = tool_alloc(n + 1, 1);
        memcpy(v.text, p, n);
        v.number = strtod(v.text, NULL);
    }
    return v;
}

json_value json_get(const char *json, const char *path)
{
    const json_value missing = { JSON_MISSING, 0.0, NULL };
    const char *p = skip_blanks(json);

    while (*path != '\0') {
        const size_t length = strcspn(path, ".");
        const char *found = NULL;
        if (*p != '{') {
            return missing;
        }
        p = skip_blanks(p + 1);
        while (*p == '"') {
            char *key = decode_string(p);
            p = skip_blanks(skip_blanks(skip_string(p)) + 1);
            if (strlen(key) == length && strncmp(key, path, length) == 0) {
                found = p; /* the last one counts */
            }
            free(key);
            p = skip_blanks(skip_value(p, 0));
            p = skip_blanks(p + (*p == ','));
        }
        if (found == NULL) {
            return missing;
        }
        p = found;
        path += length;
        path += *path == '.';
    }
    return read_value(p);
}

void json_free(json_value *value)
{
    free(value->text);
    value->text = NULL;
}
