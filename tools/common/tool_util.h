/**
 * @file tool_util.h
 * @brief Small helpers shared by the analysis tools: UTF-8 arguments and file
 * names on Windows, number parsing and a CSV reader.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOL_UTIL_H
#define KG_TOOL_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__)
#define TOOL_PRINTF(text, args) __attribute__((format(printf, text, args)))
#else
#define TOOL_PRINTF(text, args)
#endif

/** Prints "out of memory" and ends the program if the allocation fails. */
void *tool_alloc(size_t count, size_t size);

/**
 * @brief Replaces argv by its UTF-8 version on Windows and sets the console to
 * UTF-8 until the program ends, so names with non-ASCII letters work. Does nothing on other systems.
 */
void tool_utf8_arguments(int *argc, char ***argv);

/** fopen() for a UTF-8 path on every system. */
FILE *tool_fopen(const char *path, const char *mode);

/** Reads a whole file; returns a NUL-terminated buffer to free, or NULL. */
char *tool_read_file(const char *path, size_t *size);

/** Whole text (surrounding blanks allowed) as a number. */
bool tool_parse_number(const char *text, double *out);

/** File name without folder and last suffix: "a/run.x.csv" -> "run.x". Free it. */
char *tool_path_stem(const char *path);

/** Path with its last suffix replaced: ("a/run.csv", ".mp4") -> "a/run.mp4". Free it. */
char *tool_path_with_suffix(const char *path, const char *suffix);

/**
 * @brief Value of the option at argv[*i]: "--name=value" or the next argument.
 * @return The value, or NULL if it is missing.
 */
const char *tool_option_value(int argc, char **argv, int *i);

/** True if @p arg is "--name" or "--name=...". */
bool tool_is_option(const char *arg, const char *name);

/** A parsed CSV file with a header line. */
typedef struct {
    char *text;   /**< file contents, cells point into it */
    char **cells; /**< rows x columns, NULL for a missing cell */
    size_t rows;  /**< without the header */
    size_t columns;
    char **names;
} csv_table;

/** @return 0, or -1 if the file cannot be read. */
int csv_load(const char *path, csv_table *table);
void csv_free(csv_table *table);
/** Column index, or -1. */
int csv_column(const csv_table *table, const char *name);
/** Cell text, or NULL if the column or the cell does not exist. */
const char *csv_cell(const csv_table *table, size_t row, int column);

#ifdef __cplusplus
}
#endif

#endif /* KG_TOOL_UTIL_H */
