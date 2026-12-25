/**
 * @file test_bench_grade.c
 * @brief Console lines, CSV rows and grades against the original bench test.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "bench_grade.h"
#include "kg_test.h"

static void check_line(const kg_golden_t *g)
{
    static uint8_t text[4096], expected[256];
    const size_t length = kg_golden_bytes(g->field[2], expected, sizeof(expected));
    bench_sample_t sample;
    char row[256] = "";

    kg_golden_bytes(g->field[1], text, sizeof(text));
    if (bench_parse_line((const char *)text, &sample)) {
        sample.t = 12.3456;
        CHECK(bench_csv_row(&sample, row, sizeof(row)));
        CHECK(!bench_csv_row(&sample, row, length));
        CHECK(bench_csv_row(&sample, row, length + 1));
    }
    if (!CHECK_TEXT(row, (const char *)expected)) {
        printf("        line %d: '%s' gave '%s', not '%s'\n", g->line, text, row, expected);
    }
}

static void check_grade(const kg_golden_t *g)
{
    static uint8_t detail[256];
    const char *rule = g->field[1];
    double v[3] = { 0.0 };
    bench_result_t r = { 0 };

    kg_golden_bytes(g->field[3], detail, sizeof(detail));
    for (int i = 0; i < 3 && 4 + i < g->count; i++) {
        v[i] = kg_golden_number(g, 4 + i);
    }
    if (strcmp(rule, "still") == 0) {
        bench_range_t range = { 0 };

        for (int i = 4; i < g->count; i++) {
            bench_range_add(&range, (int32_t)kg_golden_number(g, i));
        }
        bench_grade_still(&r, &range);
    } else if (strcmp(rule, "direction") == 0) {
        bench_grade_direction(&r, (int64_t)v[0], (int64_t)v[1]);
    } else if (strcmp(rule, "turn") == 0) {
        bench_grade_full_turn(&r, (int64_t)v[0]);
    } else if (strcmp(rule, "return") == 0) {
        bench_grade_return(&r, (int64_t)v[0]);
    } else if (strcmp(rule, "quiet") == 0) {
        bench_grade_quiet(&r, (int64_t)v[0], "right encoder");
    } else if (strcmp(rule, "link") == 0) {
        bench_grade_link(&r, v[0], v[1], "packets/s");
    } else if (strcmp(rule, "Lost") == 0) {
        bench_grade_loss(&r, (uint64_t)v[0], (uint64_t)v[1]);
    } else if (CHECK(strcmp(rule, "CRC") == 0)) {
        bench_grade_crc(&r, (uint64_t)v[2]);
    }
    CHECK_TEXT(bench_grade_name(r.grade), g->field[2]);
    if (!CHECK_TEXT(r.detail, (const char *)detail)) {
        printf("        line %d: '%s', not '%s'\n", g->line, r.detail, detail);
    }
}

static void test_golden_bench(void)
{
    static kg_golden_t g;

    if (!kg_golden_open(&g, "bench.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        if (strcmp(g.field[0], "line") == 0) {
            check_line(&g);
        } else {
            check_grade(&g);
        }
    }
}

static void test_values_of_a_line(void)
{
    bench_sample_t s = { .t = 1.5 };

    CHECK(bench_parse_line("\x1b[0;32mI (12345) GONIO: LEFT  count=  1234 angle=  22.21 deg | "
                           "RIGHT count=   -56 angle=  -1.01 deg | dropped=3\x1b[0m", &s));
    CHECK(s.left == 1234 && s.right == -56 && s.dropped == 3);
    CHECK(s.left_deg == 22.21 && s.right_deg == -1.01);
}

static void test_numbers_that_do_not_fit(void)
{
    bench_sample_t s;

    CHECK(!bench_parse_line("LEFT count=2147483648 angle=1 deg | RIGHT count=1 angle=1 deg | "
                            "dropped=1", &s));
    CHECK(!bench_parse_line("LEFT count=1 angle=1 deg | RIGHT count=99999999999999999999999999"
                            "9999999999 angle=1 deg | dropped=1", &s));
    CHECK(!bench_parse_line("LEFT count=1 angle=0.0.2 deg | RIGHT count=1 angle=1 deg | "
                            "dropped=1", &s));
}

int main(void)
{
    test_golden_bench();
    test_values_of_a_line();
    test_numbers_that_do_not_fit();
    return kg_test_result("test_bench_grade");
}
