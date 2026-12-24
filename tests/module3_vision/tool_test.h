/**
 * @file tool_test.h
 * @brief Helpers shared by the tests of the analysis tools.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOL_TEST_H
#define KG_TOOL_TEST_H

#include "kg_test.h"

/** Repeatable normal distribution: sum of twelve uniform numbers. */
static inline double noise(uint32_t *state, double deviation)
{
    double sum = -6.0;
    for (int i = 0; i < 12; i++) {
        *state = *state * 1664525U + 1013904223U;
        sum += (double)(*state >> 8) / 16777216.0;
    }
    return sum * deviation;
}

typedef int (*tool_main)(int argc, char **argv, FILE *out, FILE *err);

/** Runs a tool with the arguments (NULL at the end); its output goes to @p text. */
static inline int run_tool(tool_main tool, const char **arguments, char *text, size_t size)
{
    char *argv[16] = { (char *)"tool" };
    int argc = 1;
    FILE *out = tmpfile(), *err = tmpfile();
    if (out == NULL || err == NULL) {
        printf("cannot create a temporary file\n");
        exit(2);
    }
    for (; arguments[argc - 1] != NULL; argc++) {
        argv[argc] = (char *)arguments[argc - 1];
    }
    const int code = tool(argc, argv, out, err);
    rewind(out);
    text[fread(text, 1, size - 1, out)] = '\0';
    (void)fclose(out);
    (void)fclose(err);
    return code;
}

static inline FILE *create(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        printf("cannot write %s\n", path);
        exit(2);
    }
    return f;
}

#endif /* KG_TOOL_TEST_H */
