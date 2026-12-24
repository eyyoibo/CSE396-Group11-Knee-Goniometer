/**
 * @file text.c
 * @brief Locale-independent number and text conversion (see text.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "text.h"

#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool kg_is_space(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x1C && c <= 0x1F);
}

kg_span_t kg_trim(kg_span_t text)
{
    while (text.length > 0 && kg_is_space(text.start[0])) {
        text.start++;
        text.length--;
    }
    while (text.length > 0 && kg_is_space(text.start[text.length - 1])) {
        text.length--;
    }
    return text;
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

bool kg_parse_i32(kg_span_t text, int32_t *out)
{
    bool negative = false;
    int64_t value = 0;

    text = kg_trim(text);
    if (text.length > 0 && (text.start[0] == '+' || text.start[0] == '-')) {
        negative = text.start[0] == '-';
        text.start++;
        text.length--;
    }
    if (text.length == 0) {
        return false;
    }
    for (size_t i = 0; i < text.length; i++) {
        if (!is_digit(text.start[i])) {
            return false;
        }
        value = value * 10 + (text.start[i] - '0');
        if (value > (int64_t)INT32_MAX + 1) {
            return false;
        }
    }
    value = negative ? -value : value;
    if (value > INT32_MAX) {
        return false;
    }
    *out = (int32_t)value;
    return true;
}

/** Skips digits from @p i on; returns the new position. */
static size_t skip_digits(kg_span_t text, size_t i)
{
    while (i < text.length && is_digit(text.start[i])) {
        i++;
    }
    return i;
}

/** [sign] digits [. digits] [e [sign] digits], with a digit before the exponent. */
static bool is_decimal_number(kg_span_t text)
{
    size_t i = 0;
    size_t digits;
    size_t end;

    if (i < text.length && (text.start[i] == '+' || text.start[i] == '-')) {
        i++;
    }
    end = skip_digits(text, i);
    digits = end - i;
    i = end;
    if (i < text.length && text.start[i] == '.') {
        i++;
        end = skip_digits(text, i);
        digits += end - i;
        i = end;
    }
    if (digits == 0) {
        return false;
    }
    if (i < text.length && (text.start[i] == 'e' || text.start[i] == 'E')) {
        i++;
        if (i < text.length && (text.start[i] == '+' || text.start[i] == '-')) {
            i++;
        }
        end = skip_digits(text, i);
        if (end == i) {
            return false;
        }
        i = end;
    }
    return i == text.length;
}

bool kg_parse_double(kg_span_t text, double *out)
{
    char copy[64];
    char *point;
    double value;

    text = kg_trim(text);
    if (text.length >= sizeof(copy) || !is_decimal_number(text)) {
        return false;
    }
    memcpy(copy, text.start, text.length);
    copy[text.length] = '\0';
    point = strchr(copy, '.');
    if (point != NULL) {
        *point = localeconv()->decimal_point[0]; /* what strtod() expects */
    }
    value = strtod(copy, NULL);
    if (!isfinite(value)) {
        return false;
    }
    *out = value;
    return true;
}

/** Undoes the locale's decimal point in what snprintf() wrote; see kg_format_g(). */
static size_t with_point(int length, char *out, size_t capacity)
{
    char *point;

    if (length <= 0 || (size_t)length >= capacity) {
        return 0;
    }
    point = strchr(out, localeconv()->decimal_point[0]);
    if (point != NULL) {
        *point = '.';
    }
    return (size_t)length;
}

size_t kg_format_g(double value, int precision, char *out, size_t capacity)
{
    return with_point(snprintf(out, capacity, "%.*g", precision, value), out, capacity);
}

size_t kg_format_f(double value, int decimals, char *out, size_t capacity)
{
    return with_point(snprintf(out, capacity, "%.*f", decimals, value), out, capacity);
}
