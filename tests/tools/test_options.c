/**
 * @file test_options.c
 * @brief Command line options: the rules of argparse the tools rely on.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_test.h"
#include "options.h"

typedef struct {
    const char *port, *side, *tcp;
    int baud;
    double noise;
    bool list, live;
} values_t;

/** Parses up to four arguments; NULL ends them. */
static int parse(values_t *v, bool one_of, const char *a, const char *b, const char *c,
                 const char *d)
{
    static const char *const SIDES[] = { "left", "right", NULL };
    const option_t options[] = {
        { "--port", OPTION_TEXT, &v->port, "PORT", "", NULL, one_of },
        { "--tcp", OPTION_TEXT, &v->tcp, "ADDRESS", "", NULL, one_of },
        { "--side", OPTION_TEXT, &v->side, "SIDE", "", SIDES, false },
        { "--baud", OPTION_INT, &v->baud, "BAUD", "", NULL, false },
        { "--noise", OPTION_NUMBER, &v->noise, "DEG", "", NULL, false },
        { "--list", OPTION_FLAG, &v->list, NULL, "", NULL, false },
        { "--live", OPTION_FLAG, &v->live, NULL, "", NULL, false },
    };
    const option_table_t table = { "tool", "A tool", options, 7 };
    char *argv[] = { "tool", (char *)a, (char *)b, (char *)c, (char *)d, NULL };
    int argc = 1;

    *v = (values_t){ .port = "auto", .side = "left", .baud = 115200, .noise = 0.3 };
    while (argv[argc] != NULL) {
        argc++;
    }
    return options_parse(&table, argc, argv);
}

int main(void)
{
    values_t v;

    CHECK(parse(&v, false, NULL, NULL, NULL, NULL) == -1);
    CHECK_TEXT(v.port, "auto");
    CHECK(v.baud == 115200 && !v.list && !v.live);

    CHECK(parse(&v, false, "--port", "COM7", "--baud=9600", "--live") == -1);
    CHECK_TEXT(v.port, "COM7");
    CHECK(v.baud == 9600 && !v.list && v.live);
    CHECK(parse(&v, false, "--port=", "--no", "-1.5", NULL) == -1); /* abbreviation, negative */
    CHECK_TEXT(v.port, "");
    CHECK(v.noise == -1.5);
    CHECK(parse(&v, false, "--port", "", "--side", "right") == -1);
    CHECK_TEXT(v.port, "");
    CHECK_TEXT(v.side, "right");
    CHECK(parse(&v, false, "--port", "a=b", "--baud", " 5 ") == -1);
    CHECK_TEXT(v.port, "a=b");
    CHECK(v.baud == 5);

    CHECK(parse(&v, false, "-h", NULL, NULL, NULL) == 0);
    CHECK(parse(&v, false, "--he", "--nonsense", NULL, NULL) == 0);
    CHECK(parse(&v, false, "--li", NULL, NULL, NULL) == 2); /* --list or --live */
    CHECK(parse(&v, false, "--", NULL, NULL, NULL) == 2);
    CHECK(parse(&v, false, "--ports", "x", NULL, NULL) == 2);
    CHECK(parse(&v, false, "COM7", NULL, NULL, NULL) == 2);
    CHECK(parse(&v, false, "--list=1", NULL, NULL, NULL) == 2);
    CHECK(parse(&v, false, "--port", NULL, NULL, NULL) == 2);
    CHECK(parse(&v, false, "--port", "--list", NULL, NULL) == 2);
    CHECK(parse(&v, false, "--side", "both", NULL, NULL) == 2);
    CHECK(parse(&v, false, "--baud", "fast", NULL, NULL) == 2);
    CHECK(parse(&v, false, "--baud", "1.5", NULL, NULL) == 2);
    CHECK(parse(&v, false, "--baud", "99999999999", NULL, NULL) == 2);
    CHECK(parse(&v, false, "--noise", "0x10", NULL, NULL) == 2);
    CHECK(parse(&v, false, "--noise", "1,5", NULL, NULL) == 2);
    CHECK(parse(&v, false, "--noise", "", NULL, NULL) == 2);

    CHECK(parse(&v, true, "--list", NULL, NULL, NULL) == 2); /* one of them is required */
    CHECK(parse(&v, true, "--port", "a", NULL, NULL) == -1);
    CHECK(parse(&v, true, "--port", "a", "--tcp", "b") == 2);
    CHECK(parse(&v, true, "--tcp", "a", "--tcp", "b") == -1);
    CHECK_TEXT(v.tcp, "b");
    return kg_test_result("test_options");
}
