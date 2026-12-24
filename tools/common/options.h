/**
 * @file options.h
 * @brief Command line options with the rules of Python's argparse: "--name
 * value", "--name=value", unique abbreviations, -h, exit code 2 for errors.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOLS_OPTIONS_H
#define KG_TOOLS_OPTIONS_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    OPTION_FLAG,  /**< bool, no value */
    OPTION_TEXT,  /**< const char *   */
    OPTION_INT,   /**< int            */
    OPTION_NUMBER /**< double         */
} option_kind_t;

typedef struct {
    const char *name; /**< With the dashes                                   */
    option_kind_t kind;
    void *value;         /**< Set when the option is given; holds the default */
    const char *metavar; /**< Name of the value in the help                   */
    const char *help;
    const char *const *choices; /**< Accepted texts, NULL-terminated, or NULL */
    bool one_of; /**< Exactly one option with this mark has to be given       */
} option_t;

typedef struct {
    const char *program;
    const char *description;
    const option_t *options;
    size_t count;
} option_table_t;

/** @return -1 to go on, otherwise the exit code (0 after the help, 2 after an error). */
int options_parse(const option_table_t *table, int argc, char **argv);

/** Prints the usage line and the message to stderr; returns the exit code 2. */
int options_error(const option_table_t *table, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

/** Whole text as a decimal integer, blanks around it allowed. */
bool options_int(const char *text, int *out);

#endif /* KG_TOOLS_OPTIONS_H */
