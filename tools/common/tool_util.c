/**
 * @file tool_util.c
 * @brief Helpers of the analysis tools, see tool_util.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "tool_util.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
/* shellapi.h needs windows.h first */
#include <shellapi.h>
#endif

void *tool_alloc(size_t count, size_t size)
{
    void *p = calloc(count ? count : 1, size);
    if (p == NULL) {
        (void)fputs("out of memory\n", stderr);
        exit(1);
    }
    return p;
}

#ifdef _WIN32
static wchar_t *widen(const char *text)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *wide = tool_alloc(n > 0 ? (size_t)n : 1, sizeof *wide);
    (void)MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, n);
    return wide;
}

static UINT previous_code_page;

static void restore_code_page(void)
{
    (void)SetConsoleOutputCP(previous_code_page);
}

void tool_utf8_arguments(int *argc, char ***argv)
{
    int n = 0;
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &n);
    if (wide == NULL) {
        return;
    }
    char **out = tool_alloc((size_t)n + 1, sizeof *out);
    for (int i = 0; i < n; i++) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
        out[i] = tool_alloc(size > 0 ? (size_t)size : 1, 1);
        (void)WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, out[i], size, NULL, NULL);
    }
    (void)LocalFree(wide);
    previous_code_page = GetConsoleOutputCP();
    if (previous_code_page != 0 && SetConsoleOutputCP(CP_UTF8)) {
        (void)atexit(restore_code_page);
    }
    *argc = n;
    *argv = out; /* lives as long as the program */
}

FILE *tool_fopen(const char *path, const char *mode)
{
    wchar_t *wide_path = widen(path), *wide_mode = widen(mode);
    FILE *f = _wfopen(wide_path, wide_mode);
    free(wide_path);
    free(wide_mode);
    return f;
}
#else
void tool_utf8_arguments(int *argc, char ***argv)
{
    (void)argc;
    (void)argv;
}

FILE *tool_fopen(const char *path, const char *mode)
{
    return fopen(path, mode);
}
#endif

char *tool_read_file(const char *path, size_t *size)
{
    FILE *f = tool_fopen(path, "rb");
    size_t used = 0, capacity = 1 << 16;
    if (f == NULL) {
        return NULL;
    }
    char *text = tool_alloc(capacity, 1);
    for (;;) {
        used += fread(text + used, 1, capacity - used - 1, f);
        if (used < capacity - 1) {
            break;
        }
        char *larger = tool_alloc(capacity * 2, 1);
        memcpy(larger, text, used);
        free(text);
        text = larger;
        capacity *= 2;
    }
    const bool failed = ferror(f) != 0;
    (void)fclose(f);
    if (failed) {
        free(text);
        return NULL;
    }
    text[used] = '\0';
    if (size != NULL) {
        *size = used;
    }
    return text;
}

bool tool_parse_number(const char *text, double *out)
{
    char *end = NULL;
    if (text == NULL || strpbrk(text, "xX") != NULL) { /* no hexadecimal numbers */
        return false;
    }
    const double value = strtod(text, &end);
    if (end == text) {
        return false;
    }
    while (isspace((unsigned char)*end)) {
        end++;
    }
    if (*end != '\0') {
        return false;
    }
    *out = value;
    return true;
}

static const char *file_name(const char *path)
{
    const char *name = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            name = p + 1;
        }
    }
    return name;
}

/** Length of the path without its last suffix; a leading dot is no suffix. */
static size_t length_without_suffix(const char *path)
{
    const char *name = file_name(path);
    const char *dot = strrchr(name, '.');
    return dot != NULL && dot != name && dot[1] != '\0' ? (size_t)(dot - path) : strlen(path);
}

char *tool_path_with_suffix(const char *path, const char *suffix)
{
    const size_t n = length_without_suffix(path), m = strlen(suffix);
    char *out = tool_alloc(n + m + 1, 1);
    memcpy(out, path, n);
    memcpy(out + n, suffix, m);
    return out;
}

char *tool_path_stem(const char *path)
{
    return tool_path_with_suffix(file_name(path), "");
}

bool tool_is_option(const char *arg, const char *name)
{
    const size_t n = strlen(name);
    return strncmp(arg, name, n) == 0 && (arg[n] == '\0' || arg[n] == '=');
}

const char *tool_option_value(int argc, char **argv, int *i)
{
    const char *equals = strchr(argv[*i], '=');
    if (equals != NULL) {
        return equals + 1;
    }
    if (*i + 1 >= argc) {
        return NULL;
    }
    (*i)++;
    return argv[*i];
}

/* ----------------------------------------------------------------
 * CSV
 * ---------------------------------------------------------------- */

/**
 * Cuts the next cell out of the text at *p (quotes removed in place) and moves
 * *p behind it. Returns true if the cell was the last one of its line.
 */
static bool next_cell(char **p, char **cell)
{
    char *in = *p, *out = *p;
    bool quoted = false;

    *cell = out;
    for (; *in != '\0'; in++) {
        if (quoted) {
            if (*in == '"' && in[1] == '"') {
                *out++ = *in++;
            } else if (*in == '"') {
                quoted = false;
            } else {
                *out++ = *in;
            }
        } else if (*in == '"' && out == *cell) {
            quoted = true;
        } else if (*in == ',' || *in == '\n' || *in == '\r') {
            break;
        } else {
            *out++ = *in;
        }
    }
    const char stop = *in;
    if (stop == '\r' && in[1] == '\n') {
        in++;
    }
    *p = stop == '\0' ? in : in + 1;
    *out = '\0';
    return stop != ',';
}

static char *skip_empty_lines(char *p)
{
    return p + strspn(p, "\r\n");
}

int csv_load(const char *path, csv_table *table)
{
    memset(table, 0, sizeof *table);
    table->text = tool_read_file(path, NULL);
    if (table->text == NULL) {
        return -1;
    }
    char *p = skip_empty_lines(table->text), *cell;

    /* Upper limits: one row per line break and one column per comma. */
    size_t lines = 1, commas = 1;
    for (const char *c = p; *c != '\0'; c++) {
        lines += *c == '\n' || *c == '\r';
    }
    for (const char *c = p; *c != '\0' && *c != '\n' && *c != '\r'; c++) {
        commas += *c == ',';
    }
    table->names = tool_alloc(commas, sizeof *table->names);
    if (*p == '\0') {
        return 0;
    }
    bool last = false;
    while (!last) {
        last = next_cell(&p, &cell);
        table->names[table->columns++] = cell;
    }
    table->cells = tool_alloc(lines * table->columns, sizeof *table->cells);
    for (p = skip_empty_lines(p); *p != '\0'; p = skip_empty_lines(p)) {
        size_t column = 0;
        for (last = false; !last; column++) {
            last = next_cell(&p, &cell);
            if (column < table->columns) {
                table->cells[table->rows * table->columns + column] = cell;
            }
        }
        table->rows++;
    }
    return 0;
}

void csv_free(csv_table *table)
{
    free(table->text);
    free(table->cells);
    free(table->names);
    memset(table, 0, sizeof *table);
}

int csv_column(const csv_table *table, const char *name)
{
    for (size_t i = 0; i < table->columns; i++) {
        if (strcmp(table->names[i], name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

const char *csv_cell(const csv_table *table, size_t row, int column)
{
    return column < 0 ? NULL : table->cells[row * table->columns + (size_t)column];
}
