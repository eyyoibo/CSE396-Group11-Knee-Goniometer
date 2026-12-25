/**
 * @file bench_grade.h
 * @brief Bench test: readings, their CSV rows and the PASS / WARN / FAIL rules.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOLS_BENCH_GRADE_H
#define KG_TOOLS_BENCH_GRADE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BENCH_DEG_PER_COUNT (360.0 / 20000.0)

/** One reading of both encoders. */
typedef struct {
    double t; /**< Seconds since the port was opened */
    int32_t left;
    int32_t right;
    double left_deg;
    double right_deg;
    int64_t dropped;
} bench_sample_t;

/** Reads a line of the firmware's debug_print_task; false for any other line. */
bool bench_parse_line(const char *text, bench_sample_t *out);

/** CSV row of a console reading, without line end; false if it does not fit. */
bool bench_csv_row(const bench_sample_t *sample, char *out, size_t capacity);

/** Number, minimum and maximum of the counts seen; starts as {0}. */
typedef struct {
    size_t n;
    int32_t low;
    int32_t high;
} bench_range_t;

void bench_range_add(bench_range_t *range, int32_t count);
int64_t bench_range_spread(const bench_range_t *range);

typedef enum { BENCH_PASS, BENCH_WARN, BENCH_FAIL } bench_grade_t;

const char *bench_grade_name(bench_grade_t grade);

typedef struct {
    char name[64];
    bench_grade_t grade;
    char detail[160];
} bench_result_t;

/* Every rule fills in grade and detail; the caller sets the name. */

/** Count spread while untouched: up to 2 PASS, up to 10 WARN. */
void bench_grade_still(bench_result_t *out, const bench_range_t *range);
/** Both moves above 500 counts and in opposite directions. */
void bench_grade_direction(bench_result_t *out, int64_t forward, int64_t backward);
/** One revolution against 20000 counts: within 1 % PASS, 5 % WARN. */
void bench_grade_full_turn(bench_result_t *out, int64_t delta);
/** Back at the mark after swinging: up to 10 counts PASS, 50 WARN. */
void bench_grade_return(bench_result_t *out, int64_t delta);
/** Counts that must not move: up to 2 PASS, up to 10 WARN. */
void bench_grade_quiet(bench_result_t *out, int64_t spread, const char *what);
/** Rate within 30 % of the expected one. */
void bench_grade_link(bench_result_t *out, double rate, double expected, const char *unit);
/** Lost packets: below 1 % PASS, below 5 % WARN. */
void bench_grade_loss(bench_result_t *out, uint64_t received, uint64_t lost);
/** CRC errors: none PASS, otherwise WARN. */
void bench_grade_crc(bench_result_t *out, uint64_t crc_errors);

#endif /* KG_TOOLS_BENCH_GRADE_H */
