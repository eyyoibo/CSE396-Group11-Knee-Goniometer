/**
 * @file text.h
 * @brief Internal to libkg: number and text conversion that does not depend
 * on the C locale (a Turkish locale would write "2,5").
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TEXT_H
#define KG_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** A piece of text that is not NUL-terminated. */
typedef struct {
    const char *start;
    size_t length;
} kg_span_t;

bool kg_is_space(char c);

/** The text without leading and trailing whitespace. */
kg_span_t kg_trim(kg_span_t text);

/** Whole text as a decimal integer, sign and surrounding spaces allowed. */
bool kg_parse_i32(kg_span_t text, int32_t *out);

/** Whole text as a finite decimal number with '.' as the decimal point. */
bool kg_parse_double(kg_span_t text, double *out);

/**
 * Formats like printf("%.*g") with '.' as the decimal point.
 * Returns the length, or 0 if it does not fit.
 */
size_t kg_format_g(double value, int precision, char *out, size_t capacity);

/** The same for "%.*f". */
size_t kg_format_f(double value, int decimals, char *out, size_t capacity);

#endif /* KG_TEXT_H */
