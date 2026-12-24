/**
 * @file options.c
 * @brief Command line options (see options.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "options.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const option_table_t *table, FILE *out)
{
    fprintf(out, "usage: %s [-h]", table->program);
    for (size_t i = 0; i < table->count; i++) {
        const option_t *o = &table->options[i];

        fprintf(out, o->one_of ? " (%s" : " [%s", o->name);
        if (o->kind != OPTION_FLAG) {
            fprintf(out, " %s", o->metavar);
        }
        fputs(o->one_of ? ")" : "]", out);
    }
    fputc('\n', out);
}

static void print_help(const option_table_t *table)
{
    print_usage(table, stdout);
    printf("\n%s\n\noptions:\n  %-24s show this help message and exit\n", table->description,
           "-h, --help");
    for (size_t i = 0; i < table->count; i++) {
        const option_t *o = &table->options[i];
        char name[64];

        snprintf(name, sizeof(name), "%s %s", o->name,
                 o->kind != OPTION_FLAG ? o->metavar : "");
        printf("  %-24s %s\n", name, o->help);
    }
}

int options_error(const option_table_t *table, const char *format, ...)
{
    va_list arguments;

    print_usage(table, stderr);
    fprintf(stderr, "%s: error: ", table->program);
    va_start(arguments, format);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    return 2;
}

static bool only_blanks(const char *text)
{
    while (isspace((unsigned char)*text)) {
        text++;
    }
    return *text == '\0';
}

bool options_int(const char *text, int *out)
{
    char *end;
    long value;

    errno = 0;
    value = strtol(text, &end, 10);
    if (end == text || !only_blanks(end) || errno == ERANGE || value > INT_MAX
        || value < INT_MIN) {
        return false;
    }
    *out = (int)value;
    return true;
}

static bool parse_number(const char *text, double *out)
{
    char *end;
    const double value = strtod(text, &end);

    if (end == text || !only_blanks(end) || strpbrk(text, "xX(") != NULL) {
        return false; /* strtod() also reads 0x10 and nan(...) */
    }
    *out = value;
    return true;
}

/** "-5" and "-0.5" are values; "-x" and "--x" are options. */
static bool looks_like_option(const char *text)
{
    double number;

    return text[0] == '-' && text[1] != '\0' && !parse_number(text, &number);
}

static bool is_choice(const char *const *choices, const char *text)
{
    while (*choices != NULL && strcmp(*choices, text) != 0) {
        choices++;
    }
    return *choices != NULL;
}

static int store(const option_table_t *table, const option_t *o, const char *text)
{
    if (o->choices != NULL && !is_choice(o->choices, text)) {
        char list[128] = "";

        for (const char *const *c = o->choices; *c != NULL; c++) {
            const size_t used = strlen(list);

            snprintf(list + used, sizeof(list) - used, "%s'%s'", used > 0 ? ", " : "", *c);
        }
        return options_error(table, "argument %s: invalid choice: '%s' (choose from %s)",
                             o->name, text, list);
    }
    if (o->kind == OPTION_TEXT) {
        *(const char **)o->value = text;
    } else if (o->kind == OPTION_INT && !options_int(text, o->value)) {
        return options_error(table, "argument %s: invalid int value: '%s'", o->name, text);
    } else if (o->kind == OPTION_NUMBER && !parse_number(text, o->value)) {
        return options_error(table, "argument %s: invalid float value: '%s'", o->name, text);
    }
    return -1;
}

/** Number of options @p name (without "=value") can stand for; the last one in @p found. */
static size_t find(const option_table_t *table, const char *name, size_t length,
                   const option_t **found)
{
    size_t matches = 0;

    for (size_t i = 0; length > 2 && i < table->count; i++) {
        const option_t *o = &table->options[i];

        if (strncmp(o->name, name, length) == 0) {
            *found = o;
            if (o->name[length] == '\0') {
                return 1;
            }
            matches++;
        }
    }
    return matches;
}

int options_parse(const option_table_t *table, int argc, char **argv)
{
    const option_t *chosen = NULL;
    char names[128] = "";

    for (int i = 1; i < argc; i++) {
        const char *equals = strchr(argv[i], '=');
        const size_t length = equals != NULL ? (size_t)(equals - argv[i]) : strlen(argv[i]);
        const option_t *o = NULL;
        const char *text = NULL;
        size_t matches;
        int code;

        if (strcmp(argv[i], "-h") == 0
            || (length > 2 && length <= 6 && strncmp("--help", argv[i], length) == 0)) {
            print_help(table);
            return 0;
        }
        matches = find(table, argv[i], length, &o);
        if (matches == 0) {
            return options_error(table, "unrecognized arguments: %s", argv[i]);
        }
        if (matches > 1) {
            return options_error(table, "ambiguous option: %s", argv[i]);
        }
        if (o->one_of) {
            if (chosen != NULL && chosen != o) {
                return options_error(table, "argument %s: not allowed with argument %s",
                                     o->name, chosen->name);
            }
            chosen = o;
        }
        if (o->kind == OPTION_FLAG) {
            if (equals != NULL) {
                return options_error(table, "argument %s: ignored explicit argument '%s'",
                                     o->name, equals + 1);
            }
            *(bool *)o->value = true;
            continue;
        }
        if (equals != NULL) {
            text = equals + 1;
        } else if (i + 1 < argc && !looks_like_option(argv[i + 1])) {
            text = argv[++i];
        } else {
            return options_error(table, "argument %s: expected one argument", o->name);
        }
        code = store(table, o, text);
        if (code >= 0) {
            return code;
        }
    }
    for (size_t i = 0; i < table->count; i++) {
        if (table->options[i].one_of) {
            const size_t used = strlen(names);

            snprintf(names + used, sizeof(names) - used, " %s", table->options[i].name);
        }
    }
    if (names[0] != '\0' && chosen == NULL) {
        return options_error(table, "one of the arguments%s is required", names);
    }
    return -1;
}
