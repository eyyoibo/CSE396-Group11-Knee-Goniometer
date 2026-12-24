/**
 * @file kg_test.h
 * @brief Minimal test helpers for the C and C++ tests: CHECK macros and a
 * reader for the golden files in tests/golden/.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TEST_H
#define KG_TEST_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int kg_checks = 0;
static int kg_failures = 0;

static inline bool kg_check(bool passed, const char *text, const char *file, int line)
{
    kg_checks++;
    if (!passed) {
        kg_failures++;
        printf("  FAIL  %s:%d  %s\n", file, line, text);
    }
    return passed;
}

/** Equal within @p tolerance; NaN equals NaN and an infinity equals itself. */
static inline bool kg_near(double actual, double expected, double tolerance)
{
    if (isnan(actual) || isnan(expected)) {
        return isnan(actual) && isnan(expected);
    }
    return actual == expected || fabs(actual - expected) <= tolerance;
}

static inline bool kg_check_near(double actual, double expected, double tolerance,
                                 const char *text, const char *file, int line)
{
    bool passed = kg_check(kg_near(actual, expected, tolerance), text, file, line);

    if (!passed) {
        printf("        got %.17g, expected %.17g\n", actual, expected);
    }
    return passed;
}

#define CHECK(expr) kg_check((expr), #expr, __FILE__, __LINE__)
#define CHECK_NEAR(actual, expected, tolerance) \
    kg_check_near((actual), (expected), (tolerance), #actual " ~ " #expected, __FILE__, __LINE__)
#define CHECK_TEXT(actual, expected) \
    kg_check(strcmp((actual), (expected)) == 0, #actual " == " #expected, __FILE__, __LINE__)

/** Prints the summary; the return value of main(). */
static inline int kg_test_result(const char *name)
{
    printf("%s: %d checks, %d failed\n", name, kg_checks, kg_failures);
    return kg_failures == 0 && kg_checks > 0 ? 0 : 1;
}

/* ------------------------------------------------------------ golden files */

#ifdef KG_GOLDEN_DIR

#define KG_GOLDEN_FIELDS 64

typedef struct {
    FILE *file;
    int line;                      /**< Line number, for messages             */
    int count;                     /**< Fields on the current line            */
    char *field[KG_GOLDEN_FIELDS]; /**< The fields, valid until the next line */
    char text[8192];
} kg_golden_t;

static inline bool kg_golden_open(kg_golden_t *golden, const char *name)
{
    char path[1024];

    memset(golden, 0, sizeof(*golden));
    snprintf(path, sizeof(path), "%s/%s", KG_GOLDEN_DIR, name);
    golden->file = fopen(path, "r");
    if (!CHECK(golden->file != NULL)) {
        printf("        cannot open %s\n", path);
        return false;
    }
    return true;
}

/** Next record, split at spaces; false at the end of the file (and closes it). */
static inline bool kg_golden_next(kg_golden_t *golden)
{
    while (fgets(golden->text, (int)sizeof(golden->text), golden->file) != NULL) {
        char *next = golden->text;

        golden->line++;
        golden->count = 0;
        if (golden->text[0] == '#') {
            continue;
        }
        CHECK(strchr(golden->text, '\n') != NULL); /* the whole line fitted */
        while (golden->count < KG_GOLDEN_FIELDS) {
            next += strspn(next, " \r\n");
            if (*next == '\0') {
                break;
            }
            golden->field[golden->count++] = next;
            next += strcspn(next, " \r\n");
            if (*next != '\0') {
                *next++ = '\0';
            }
        }
        if (golden->count > 0) {
            return true;
        }
    }
    fclose(golden->file);
    golden->file = NULL;
    return false;
}

/** Field @p i as a number; fails the test if the line is shorter. */
static inline double kg_golden_number(const kg_golden_t *golden, int i)
{
    return CHECK(i < golden->count) ? strtod(golden->field[i], NULL) : NAN;
}

/** Compares @p count numbers with the fields from @p first on, to 1e-9. */
static inline void kg_golden_compare(const kg_golden_t *golden, int first, const double *actual,
                                     int count)
{
    for (int i = 0; i < count; i++) {
        if (!CHECK_NEAR(actual[i], kg_golden_number(golden, first + i), 1e-9)) {
            printf("        line %d of the golden file, field %d\n", golden->line, first + i);
        }
    }
}

/** Decodes a hex field ("-" = empty) and appends a NUL; returns the length. */
static inline size_t kg_golden_bytes(const char *hex, uint8_t *out, size_t capacity)
{
    size_t length = strcmp(hex, "-") == 0 ? 0 : strlen(hex) / 2;

    if (!CHECK(length < capacity)) {
        exit(1);
    }
    for (size_t i = 0; i < length; i++) {
        char pair[3] = { hex[2 * i], hex[2 * i + 1], '\0' };
        out[i] = (uint8_t)strtoul(pair, NULL, 16);
    }
    out[length] = 0;
    return length;
}

#endif /* KG_GOLDEN_DIR */

#endif /* KG_TEST_H */
