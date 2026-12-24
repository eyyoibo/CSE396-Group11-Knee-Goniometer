/**
 * @file golden_tokens.h
 * @brief Token reader for the golden files of the camera calculations.
 *
 * Their records can be longer than a line of kg_test.h's reader allows, so these
 * files are read token by token.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_GOLDEN_TOKENS_H
#define KG_GOLDEN_TOKENS_H

#include "kg_test.h"

/** CHECK_NEAR that also names the value and the golden line. */
static inline void check_near(double actual, double expected, double tolerance,
                              const char *what, int golden_line)
{
    (void)kg_check_near(actual, expected, tolerance, what, "golden line", golden_line);
}

/** Token reader over one golden file. */
typedef struct {
    FILE *f;
    int line;
    char token[64];
} golden;

/** Opens tests/golden/vision/<name>. */
static inline golden golden_open(const char *name)
{
    golden g = { NULL, 1, "" };
    char path[512];
    (void)snprintf(path, sizeof path, "%s/vision/%s", KG_GOLDEN_DIR, name);
    g.f = fopen(path, "r");
    if (g.f == NULL) {
        printf("cannot open %s\n", path);
        exit(2);
    }
    return g;
}

/** Next token, skipping comment lines; false at the end of the file. */
static inline bool golden_next(golden *g)
{
    int c = fgetc(g->f);
    for (;;) {
        while (c == ' ' || c == '\n' || c == '\r') {
            g->line += c == '\n';
            c = fgetc(g->f);
        }
        if (c != '#') {
            break;
        }
        while (c != '\n' && c != EOF) {
            c = fgetc(g->f);
        }
    }
    size_t n = 0;
    while (c != EOF && c != ' ' && c != '\n' && c != '\r' && n + 1 < sizeof g->token) {
        g->token[n++] = (char)c;
        c = fgetc(g->f);
    }
    g->token[n] = '\0';
    if (c != EOF) {
        (void)ungetc(c, g->f);
    }
    return n > 0;
}

static inline void golden_need(golden *g)
{
    if (!golden_next(g)) {
        printf("golden file ends early (line %d)\n", g->line);
        exit(2);
    }
}

static inline double golden_number(golden *g)
{
    char *end = NULL;
    golden_need(g);
    const double value = strtod(g->token, &end);
    if (end == g->token || *end != '\0') {
        printf("bad number '%s' (golden line %d)\n", g->token, g->line);
        exit(2);
    }
    return value;
}

static inline int golden_int(golden *g) { return (int)golden_number(g); }

/** Reads n numbers into a new array (never NULL); free it. */
static inline double *golden_array(golden *g, size_t n)
{
    double *values = malloc((n ? n : 1) * sizeof *values);
    if (values == NULL) {
        exit(2);
    }
    for (size_t i = 0; i < n; i++) {
        values[i] = golden_number(g);
    }
    return values;
}

/** Text after the next '|' up to the end of the line. */
static inline void golden_text(golden *g, char *out, size_t size)
{
    int c = fgetc(g->f);
    size_t n = 0;
    while (c != '|' && c != '\n' && c != EOF) {
        c = fgetc(g->f);
    }
    if (c == '|') {
        c = fgetc(g->f);
        while (c != '\n' && c != '\r' && c != EOF) {
            if (n + 1 < size) {
                out[n++] = (char)c;
            }
            c = fgetc(g->f);
        }
    }
    out[n] = '\0';
    if (c != EOF) {
        (void)ungetc(c, g->f);
    }
}

static inline bool golden_is(const golden *g, const char *word)
{
    return strcmp(g->token, word) == 0;
}

#endif /* KG_GOLDEN_TOKENS_H */
