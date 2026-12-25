/**
 * @file bench_grade.c
 * @brief Bench test: parsing and grading (see bench_grade.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "bench_grade.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "line_buffer.h"

#define COUNTS_PER_REVOLUTION 20000

/* ----------------------------------------------------------- console line */

/** Copies @p text without the ANSI colour codes "ESC [ digits m". */
static void strip_colours(const char *text, char *out, size_t capacity)
{
    size_t n = 0;

    while (*text != '\0' && n + 1 < capacity) {
        if (text[0] == '\x1b' && text[1] == '[') {
            const char *end = text + 2 + strspn(text + 2, "0123456789;");

            if (*end == 'm') {
                text = end + 1;
                continue;
            }
        }
        out[n++] = *text++;
    }
    out[n] = '\0';
}

static const char *skip_blanks(const char *p)
{
    return p + strspn(p, " \t\r\n\v\f");
}

/** Skips @p word and the blanks after it; NULL if it is not there. */
static const char *expect(const char *p, const char *word)
{
    const size_t length = strlen(word);

    return p != NULL && strncmp(p, word, length) == 0 ? skip_blanks(p + length) : NULL;
}

/** Copies "[-]characters" to @p out and skips it; NULL if there is no number. */
static const char *take(const char *p, const char *characters, char *out, size_t capacity)
{
    size_t length;

    if (p == NULL) {
        return NULL;
    }
    length = *p == '-' ? 1 : 0;
    length += strspn(p + length, characters);
    if (length >= capacity || length == (*p == '-' ? 1u : 0u)) {
        return NULL;
    }
    memcpy(out, p, length);
    out[length] = '\0';
    return p + length;
}

/** "count= 12 angle= 0.22 deg |" with the blanks after it; NULL if it differs. */
static const char *take_encoder(const char *p, const char *side, int32_t *count, double *degrees)
{
    char text[32], *end;
    long long value;
    const char *after_side = expect(p, side);

    if (after_side == NULL || after_side == p + strlen(side)) {
        return NULL; /* at least one blank between the words */
    }
    p = take(expect(after_side, "count="), "0123456789", text, sizeof(text));
    if (p == NULL || skip_blanks(p) == p) {
        return NULL;
    }
    value = strtoll(text, NULL, 10);
    if (value < INT32_MIN || value > INT32_MAX) {
        return NULL;
    }
    *count = (int32_t)value;
    p = take(expect(skip_blanks(p), "angle="), "0123456789.", text, sizeof(text));
    if (p == NULL) {
        return NULL;
    }
    *degrees = strtod(text, &end);
    if (end == text || *end != '\0') {
        return NULL; /* "1.2.3": a damaged line */
    }
    return expect(expect(skip_blanks(p), "deg"), "|");
}

bool bench_parse_line(const char *text, bench_sample_t *out)
{
    char line[LINE_BUFFER_SIZE], dropped[20];

    strip_colours(text, line, sizeof(line));
    for (const char *p = strstr(line, "LEFT"); p != NULL; p = strstr(p + 1, "LEFT")) {
        bench_sample_t s = { 0 };
        const char *q = take_encoder(p, "LEFT", &s.left, &s.left_deg);

        q = q != NULL ? take_encoder(q, "RIGHT", &s.right, &s.right_deg) : NULL;
        /* the digits have to follow the "=" at once */
        q = q != NULL && strncmp(q, "dropped=", 8) == 0 ? q + 8 : NULL;
        if (q != NULL && *q != '-' && take(q, "0123456789", dropped, sizeof(dropped)) != NULL) {
            s.dropped = strtoll(dropped, NULL, 10);
            *out = s;
            return true;
        }
    }
    return false;
}

/** The fewest decimals, at least one, that give the same value back. */
static void format_shortest(double value, char *out, size_t capacity)
{
    int decimals = 1;

    do {
        snprintf(out, capacity, "%.*f", decimals, value);
    } while (strtod(out, NULL) != value && ++decimals <= 17);
}

bool bench_csv_row(const bench_sample_t *s, char *out, size_t capacity)
{
    char left[64], right[64];
    int length;

    format_shortest(s->left_deg, left, sizeof(left));
    format_shortest(s->right_deg, right, sizeof(right));
    length = snprintf(out, capacity, "%.3f,%" PRId32 ",%" PRId32 ",%s,%s,%" PRId64, s->t, s->left,
                      s->right, left, right, s->dropped);
    return length > 0 && (size_t)length < capacity;
}

/* ---------------------------------------------------------------- grading */

void bench_range_add(bench_range_t *range, int32_t count)
{
    range->low = range->n == 0 || count < range->low ? count : range->low;
    range->high = range->n == 0 || count > range->high ? count : range->high;
    range->n++;
}

int64_t bench_range_spread(const bench_range_t *range)
{
    return (int64_t)range->high - range->low;
}

const char *bench_grade_name(bench_grade_t grade)
{
    static const char *const NAMES[] = { "PASS", "WARN", "FAIL" };

    return NAMES[grade];
}

static bench_grade_t up_to(int64_t value, int64_t pass, int64_t warn)
{
    return value <= pass ? BENCH_PASS : value <= warn ? BENCH_WARN : BENCH_FAIL;
}

void bench_grade_still(bench_result_t *out, const bench_range_t *range)
{
    const int64_t spread = bench_range_spread(range);

    if (range->n < 3) {
        out->grade = BENCH_FAIL;
        snprintf(out->detail, sizeof(out->detail), "not enough data");
        return;
    }
    out->grade = up_to(spread, 2, 10);
    snprintf(out->detail, sizeof(out->detail), "spread %" PRId64 " counts (%.3f deg)", spread,
             (double)spread * BENCH_DEG_PER_COUNT);
}

void bench_grade_direction(bench_result_t *out, int64_t forward, int64_t backward)
{
    const char *note = forward > 0 ? "; forward counts positive" : "; forward counts negative";

    out->grade = BENCH_PASS;
    if (llabs(forward) < 500 || llabs(backward) < 500) {
        out->grade = BENCH_FAIL;
        note = " (turn at least a quarter turn each way)";
    } else if ((forward > 0) == (backward > 0)) {
        out->grade = BENCH_FAIL;
        note = " (same sign: channel A or B missing?)";
    }
    snprintf(out->detail, sizeof(out->detail),
             "forward %+" PRId64 ", backward %+" PRId64 " counts%s", forward, backward, note);
}

void bench_grade_full_turn(bench_result_t *out, int64_t delta)
{
    const double turned = (double)llabs(delta);
    const double percent = 100.0 * fabs(turned - COUNTS_PER_REVOLUTION) / COUNTS_PER_REVOLUTION;
    const char *hint = "";

    out->grade = percent <= 1.0 ? BENCH_PASS : percent <= 5.0 ? BENCH_WARN : BENCH_FAIL;
    if (turned < COUNTS_PER_REVOLUTION * 0.6 && turned > COUNTS_PER_REVOLUTION * 0.4) {
        hint = " (about half: one channel may count single edges only)";
    } else if (turned < COUNTS_PER_REVOLUTION * 0.3) {
        hint = " (far too low: was the turn complete? channel missing?)";
    }
    snprintf(out->detail, sizeof(out->detail),
             "%+" PRId64 " counts, expected +/-%d (%.2f %% off)%s", delta, COUNTS_PER_REVOLUTION,
             percent, hint);
}

void bench_grade_return(bench_result_t *out, int64_t delta)
{
    out->grade = up_to(llabs(delta), 10, 50);
    snprintf(out->detail, sizeof(out->detail), "%+" PRId64 " counts from the start (%+.2f deg)",
             delta, (double)delta * BENCH_DEG_PER_COUNT);
}

void bench_grade_quiet(bench_result_t *out, int64_t spread, const char *what)
{
    out->grade = up_to(spread, 2, 10);
    snprintf(out->detail, sizeof(out->detail), "%s moved %" PRId64 " counts", what, spread);
}

void bench_grade_link(bench_result_t *out, double rate, double expected, const char *unit)
{
    out->grade = 0.7 * expected <= rate && rate <= 1.3 * expected ? BENCH_PASS : BENCH_FAIL;
    snprintf(out->detail, sizeof(out->detail), "%.1f %s (expected ~%g)", rate, unit, expected);
}

void bench_grade_loss(bench_result_t *out, uint64_t received, uint64_t lost)
{
    const uint64_t total = received + lost;
    const double percent = total > 0 ? 100.0 * (double)lost / (double)total : 100.0;

    out->grade = percent < 1.0 ? BENCH_PASS : percent < 5.0 ? BENCH_WARN : BENCH_FAIL;
    snprintf(out->detail, sizeof(out->detail), "%" PRIu64 " of %" PRIu64 " (%.2f %%)", lost,
             total, percent);
}

void bench_grade_crc(bench_result_t *out, uint64_t crc_errors)
{
    out->grade = crc_errors == 0 ? BENCH_PASS : BENCH_WARN;
    snprintf(out->detail, sizeof(out->detail), "%" PRIu64, crc_errors);
}
