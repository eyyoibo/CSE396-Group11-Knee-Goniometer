/**
 * @file test_session_summary.c
 * @brief kg/session_summary.h: reading recordings back and their summary.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/session_summary.h"
#include "kg_test.h"

#include <locale.h>

#define ROWS_MAX 16

static bool parse(const char *line, kg_session_row_t *row)
{
    return kg_session_csv_parse_row(line, strlen(line), KG_SESSION_CSV_COLUMNS, row) == KG_OK;
}

static bool same_row(const kg_session_row_t *a, const kg_session_row_t *b, double tolerance)
{
    return a->timestamp_ms == b->timestamp_ms && a->seq == b->seq
           && a->left_count == b->left_count && a->right_count == b->right_count
           && kg_near(a->left_angle, b->left_angle, tolerance)
           && kg_near(a->right_angle, b->right_angle, tolerance)
           && a->camera_side == b->camera_side
           && kg_near(a->camera_angle, b->camera_angle, 0.0005001)
           && kg_near(a->camera_ankle, b->camera_ankle, 0.0005001)
           && kg_near(a->visibility, b->visibility, 0.0005001) && a->valid == b->valid;
}

static void test_round_trip(void)
{
    static const kg_session_row_t rows[] = {
        { 1000, 7, -12, 34, 12.5, -0.018, KG_SIDE_NONE, NAN, NAN, NAN, false },
        { UINT32_MAX, UINT32_MAX, INT32_MIN, INT32_MAX, -360.0, 141.9999, KG_RIGHT, 88.125,
          -7.5, 0.987, true },
        { 0, 0, 0, 0, NAN, 0.0, KG_LEFT, NAN, 3.25, 0.4, false },
    };

    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
        for (int decimals = 3; decimals <= 4; decimals++) {
            char line[KG_SESSION_CSV_ROW_MAX + 2];
            kg_session_row_t back;

            CHECK(kg_session_csv_row(&rows[i], decimals, line, KG_SESSION_CSV_ROW_MAX) == KG_OK);
            CHECK(parse(line, &back));
            CHECK(same_row(&rows[i], &back, decimals == 3 ? 5.001e-4 : 5.001e-5));
            CHECK(parse(strcat(line, "\r\n"), &back));
        }
    }
}

static void test_damaged_rows(void)
{
    static const char *const bad[] = {
        "",
        "1000",
        "1000,7,1,2,3.0,4.0",                          /* cut                    */
        "1000,7,1,2,3.0,4.0,left,5.0,6.0,0.9",         /* the flag is missing    */
        "1000,7,1,2,3.0,4.0,left,5.0,6.0,0.9,",        /* the flag is empty      */
        "1000,7,1,2,3.0,4.0,left,5.0,6.0,0.9,2",
        "1000,7,1,2,3.0,4.0,left,5.0,6.0,0.9,1,9",     /* one cell too many      */
        ",7,1,2,3.0,4.0,left,5.0,6.0,0.9,1",
        "-1,7,1,2,3.0,4.0,left,5.0,6.0,0.9,1",
        "4294967296,7,1,2,3.0,4.0,left,5.0,6.0,0.9,1",
        "1000,7,1.5,2,3.0,4.0,left,5.0,6.0,0.9,1",
        "1000,7,1,2147483648,3.0,4.0,left,5.0,6.0,0.9,1",
        "1000,7,1,2,3.0x,4.0,left,5.0,6.0,0.9,1",
        "1000,7,1,2,nan,4.0,left,5.0,6.0,0.9,1",
        "1000,7,1,2,0x10,4.0,left,5.0,6.0,0.9,1",
        "1000,7,1,2,3.0,4.0,middle,5.0,6.0,0.9,1",
        "1000;7;1;2;3,0;4,0;left;5,0;6,0;0,9;1",       /* saved by a spreadsheet */
    };
    kg_session_row_t row = { 5, 5, 5, 5, 5, 5, KG_LEFT, 5, 5, 5, true };
    kg_session_row_t before = row;

    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        if (!CHECK(!parse(bad[i], &row))) {
            printf("        %s\n", bad[i]);
        }
    }
    CHECK(same_row(&row, &before, 0.0));
    CHECK(kg_session_csv_parse_row("1", 1, 7, &row) == KG_ERR_ARGUMENT);
    CHECK(kg_session_csv_parse_row(NULL, 0, 11, &row) == KG_ERR_ARGUMENT);
}

/** Reads a whole text; returns the number of rows, -1 if it is no recording. */
static int read_all(const char *text, kg_session_row_t *rows, size_t *damaged)
{
    kg_session_reader_t reader;
    int count = 0;

    if (kg_session_reader_init(&reader, text, strlen(text)) != KG_OK) {
        return -1;
    }
    while (count < ROWS_MAX && kg_session_reader_next(&reader, &rows[count])) {
        count++;
    }
    CHECK((size_t)count == reader.rows);
    *damaged = reader.damaged;
    return count;
}

static void test_files(void)
{
    kg_session_row_t rows[ROWS_MAX];
    size_t damaged = 9;

    /* desktop: byte order mark, CR LF, the last row cut by a crash */
    CHECK(read_all("\xEF\xBB\xBF" KG_SESSION_CSV_HEADER "\r\n"
                   "1000,1,10,20,0.1800,0.3600,left,1.250,-3.000,0.950,1\r\n"
                   "1020,2,10,20,0.1800,0.3600,,,,,0\r\n"
                   "1040,3,10,20,0.1",
                   rows, &damaged)
          == 2);
    CHECK(damaged == 1);
    CHECK(rows[0].camera_side == KG_LEFT && rows[0].camera_angle == 1.25 && rows[0].valid);
    CHECK(rows[1].seq == 2 && isnan(rows[1].camera_angle) && isnan(rows[1].visibility));

    /* mobile: LF, empty lines, the last row complete but without its line end */
    CHECK(read_all(KG_SESSION_CSV_HEADER "\n\n1000,1,10,20,0.180,0.360,right,1.250,,0.950,1\n"
                                         "broken\n1020,2,10,20,0.180,0.360,,,,,0",
                   rows, &damaged)
          == 2);
    CHECK(damaged == 1);
    CHECK(rows[0].camera_side == KG_RIGHT && isnan(rows[0].camera_ankle));

    /* old mobile version; its last row could be cut without a sign */
    CHECK(read_all("timestamp_ms,seq,left_count,right_count,left_angle,right_angle\n"
                   "1000,1,10,20,0.180,0.360\n1020,2,10,20,0.180,0.3",
                   rows, &damaged)
          == 1);
    CHECK(damaged == 1);
    CHECK(rows[0].camera_side == KG_SIDE_NONE && !rows[0].valid && isnan(rows[0].camera_angle));

    CHECK(read_all(KG_SESSION_CSV_HEADER, rows, &damaged) == 0);
    CHECK(damaged == 0);
    CHECK(read_all("", rows, &damaged) == -1);
    CHECK(read_all("a,b,c\n1,2,3\n", rows, &damaged) == -1);
    CHECK(read_all("\xEF\xBB", rows, &damaged) == -1);
}

/** Columns of a few rows, filled by the tests. */
typedef struct {
    double value[11][ROWS_MAX];
    double encoder[ROWS_MAX];
    double camera[ROWS_MAX];
    double seconds[ROWS_MAX];
    size_t count;
} table_t;

static void add(table_t *table, double ms, double seq, double left, double right, double side,
                double camera, double valid)
{
    const double row[11] = { ms, seq, 0, 0, left, right, side, camera, NAN, 0.9, valid };

    for (int c = 0; c < 11; c++) {
        table->value[c][table->count] = row[c];
    }
    table->count++;
}

static kg_session_summary_t summarise(table_t *table)
{
    double(*v)[ROWS_MAX] = table->value;
    const kg_session_columns_t columns = { table->count, v[0], v[1], v[2], v[3], v[4],
                                           v[5],         v[6], v[7], v[8], v[9], v[10] };
    kg_session_summary_t summary;

    kg_session_time(&columns, table->seconds);
    kg_session_pairs(&columns, table->encoder, table->camera);
    kg_session_summary(&columns, table->encoder, table->camera, &summary);
    return summary;
}

static void test_summary(void)
{
    static table_t t;
    kg_session_summary_t s;

    memset(&t, 0, sizeof(t));
    add(&t, 1000, 10, 10, 1, KG_LEFT, 12, 1);
    add(&t, 1020, 11, 90, 2, KG_LEFT, 89, 1);
    add(&t, 1040, 12, 50, NAN, KG_LEFT, 80, 0);       /* not valid             */
    add(&t, 1100, 15, 30, 4, KG_RIGHT, 9, 1);         /* two lost, other leg   */
    add(&t, 9100, 16, 20, 5, KG_SIDE_NONE, NAN, 0);   /* pause of 8 s          */
    add(&t, 100, 0, 20, 5, KG_RIGHT, NAN, 1);         /* restart               */
    add(&t, 120, 1, 20, 5, KG_SIDE_NONE, NAN, 0);
    s = summarise(&t);

    CHECK(s.rows == 7);
    CHECK_NEAR(s.duration_s, 8.12, 1e-9);
    CHECK_NEAR(s.rate_hz, 50.0, 1e-9);
    CHECK(s.lost == 2);
    CHECK_NEAR(s.loss_percent, 100.0 * 2 / 9, 1e-9);
    CHECK(s.restarts == 1);
    CHECK(s.leg[KG_LEFT].count == 7 && s.leg[KG_RIGHT].count == 6);
    CHECK_NEAR(s.leg[KG_LEFT].min, 10, 0);
    CHECK_NEAR(s.leg[KG_LEFT].max, 90, 0);
    CHECK_NEAR(s.leg[KG_LEFT].rom, 80, 0);
    CHECK_NEAR(s.leg[KG_LEFT].mean, 240.0 / 7, 1e-9);
    CHECK_NEAR(s.leg[KG_RIGHT].mean, 22.0 / 6, 1e-9);
    CHECK(s.camera_side == KG_LEFT);
    CHECK(s.camera_pairs[KG_LEFT] == 2 && s.camera_pairs[KG_RIGHT] == 1);
    CHECK(s.agreement.n == 3); /* differences 2, -1, 5 */
    CHECK_NEAR(s.agreement.bias, 2.0, 1e-9);
    CHECK_NEAR(s.agreement.rmse, sqrt(10.0), 1e-9);
    CHECK_NEAR(s.agreement.peak_flexion, 90, 0);
    CHECK_NEAR(t.seconds[3], 0.1, 1e-9);
    CHECK_NEAR(t.seconds[5], 8.1, 1e-9);
    CHECK_NEAR(t.seconds[6], 8.12, 1e-9);
}

/** Both 32-bit counters go through zero without a restart. */
static void test_counter_wrap(void)
{
    static table_t t;
    kg_session_summary_t s;

    memset(&t, 0, sizeof(t));
    add(&t, 4294967286.0, 4294967295.0, 1, 1, KG_SIDE_NONE, NAN, 0);
    add(&t, 10, 0, 1, 1, KG_SIDE_NONE, NAN, 0);
    s = summarise(&t);
    CHECK(s.restarts == 0 && s.lost == 0);
    CHECK_NEAR(s.duration_s, 0.02, 1e-9);
}

static void test_empty_sessions(void)
{
    static table_t t;
    kg_session_summary_t s;

    memset(&t, 0, sizeof(t));
    s = summarise(&t);
    CHECK(s.rows == 0 && s.duration_s == 0.0 && isnan(s.rate_hz) && s.loss_percent == 0.0);
    CHECK(isnan(s.leg[KG_LEFT].rom) && s.camera_side == KG_SIDE_NONE && s.agreement.n == 0);
    add(&t, 5, 5, 42, NAN, KG_SIDE_NONE, NAN, 0);
    s = summarise(&t);
    CHECK(s.rows == 1 && s.duration_s == 0.0 && s.leg[KG_LEFT].rom == 0.0);
    CHECK(isnan(s.leg[KG_RIGHT].min) && isnan(s.rate_hz));
}

static void test_comma_locale(void)
{
    kg_session_row_t row;

    if (setlocale(LC_NUMERIC, "tr-TR") == NULL && setlocale(LC_NUMERIC, "tr_TR.UTF-8") == NULL) {
        printf("  note: no Turkish locale here, the decimal point is not tested\n");
        return;
    }
    CHECK(parse("1000,7,1,2,3.25,4.5,left,5.125,6.0,0.9,1", &row));
    CHECK(row.left_angle == 3.25 && row.camera_angle == 5.125);
    setlocale(LC_NUMERIC, "C");
}

int main(void)
{
    test_round_trip();
    test_damaged_rows();
    test_files();
    test_summary();
    test_counter_wrap();
    test_empty_sessions();
    test_comma_locale();
    return kg_test_result("session_summary");
}
