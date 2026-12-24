/**
 * @file test_session_csv.c
 * @brief kg/session_csv.h against the Python reference and by hand.
 *
 * Ports test_csv_logger.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/session_csv.h"
#include "kg_test.h"

#include <locale.h>

static kg_session_row_t encoder_row(void)
{
    kg_session_row_t row = { 1000, 7, -12, 34, 12.5, -0.018, KG_SIDE_NONE, NAN, NAN, NAN, false };
    return row;
}

static void check_row(const kg_golden_t *g)
{
    kg_session_row_t row = encoder_row();
    char expected[512];
    char line[KG_SESSION_CSV_ROW_MAX];

    row.timestamp_ms = (uint32_t)strtoull(g->field[1], NULL, 10);
    row.seq = (uint32_t)strtoull(g->field[2], NULL, 10);
    row.left_count = (int32_t)strtoll(g->field[3], NULL, 10);
    row.right_count = (int32_t)strtoll(g->field[4], NULL, 10);
    row.left_angle = kg_golden_number(g, 5);
    row.right_angle = kg_golden_number(g, 6);
    row.camera_side = strcmp(g->field[7], "left") == 0    ? KG_LEFT
                      : strcmp(g->field[7], "right") == 0 ? KG_RIGHT
                                                          : KG_SIDE_NONE;
    row.camera_angle = kg_golden_number(g, 8);
    row.camera_ankle = kg_golden_number(g, 9);
    row.visibility = kg_golden_number(g, 10);
    row.valid = g->field[11][0] == '1';
    kg_golden_bytes(g->field[12], (uint8_t *)expected, sizeof(expected));
    CHECK(kg_session_csv_row(&row, KG_SESSION_CSV_DESKTOP_DECIMALS, line, sizeof(line)) == KG_OK);
    CHECK_TEXT(line, expected);
}

static void check_name(const kg_golden_t *g)
{
    int part[6];
    char subject[64];
    char task[64];
    char expected[256];
    char name[256];

    for (int i = 0; i < 6; i++) {
        part[i] = atoi(g->field[1 + i]);
    }
    kg_golden_bytes(g->field[7], (uint8_t *)subject, sizeof(subject));
    kg_golden_bytes(g->field[8], (uint8_t *)task, sizeof(task));
    kg_golden_bytes(g->field[9], (uint8_t *)expected, sizeof(expected));
    CHECK(kg_session_file_name(&(kg_session_time_t){ part[0], part[1], part[2], part[3], part[4],
                                                     part[5] },
                               subject, task, name, sizeof(name))
          == KG_OK);
    CHECK_TEXT(name, expected);
}

static void test_golden_session_csv(void)
{
    static kg_golden_t g;
    char header[512];

    if (!kg_golden_open(&g, "session_csv.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        if (strcmp(g.field[0], "row") == 0) {
            check_row(&g);
        } else if (strcmp(g.field[0], "name") == 0) {
            check_name(&g);
        } else if (CHECK(strcmp(g.field[0], "header") == 0)) {
            kg_golden_bytes(g.field[1], (uint8_t *)header, sizeof(header));
            CHECK_TEXT(KG_SESSION_CSV_HEADER, header);
        }
    }
}

static void test_characters_a_file_name_cannot_have(void)
{
    static const char *const cases[][2] = {
        { "A/B", "A-B" },       { "A\\B", "A-B" },      { "C:1", "C-1" },
        { "what?*", "what--" }, { "<a>|\"b\"", "-a---b-" }, { "tab\there", "tab-here" },
        { "", "" },
    };
    char label[32];

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        CHECK(kg_file_label(cases[i][0], label, sizeof(label)) == KG_OK);
        CHECK_TEXT(label, cases[i][1]);
    }
}

static void test_small_buffers_are_refused(void)
{
    const kg_session_time_t when = { 2026, 1, 2, 3, 4, 5 };
    kg_session_row_t row = encoder_row();
    char line[KG_SESSION_CSV_ROW_MAX];
    size_t needed;

    CHECK(kg_session_csv_row(&row, 4, line, sizeof(line)) == KG_OK);
    needed = strlen(line) + 1;
    CHECK(kg_session_csv_row(&row, 4, line, needed) == KG_OK);
    for (size_t capacity = 1; capacity < needed; capacity++) {
        CHECK(kg_session_csv_row(&row, 4, line, capacity) == KG_ERR_SIZE);
    }
    CHECK(kg_session_csv_row(&row, 4, line, 0) == KG_ERR_ARGUMENT);
    CHECK(kg_session_file_name(&when, "SUBJ", "TASK", line, 33) == KG_ERR_SIZE);
    CHECK(kg_session_file_name(&when, "SUBJ", "TASK", line, 38) == KG_OK);
    CHECK_TEXT(line, "session_20260102_030405_SUBJ_TASK.csv");
}

/** Extreme values still fit into KG_SESSION_CSV_ROW_MAX. */
static void test_longest_row(void)
{
    kg_session_row_t row = { UINT32_MAX, UINT32_MAX, INT32_MIN, INT32_MIN, -360.0,   -360.0,
                             KG_RIGHT,   -180.0,     -180.0,    1.0,       true };
    char line[KG_SESSION_CSV_ROW_MAX];

    CHECK(kg_session_csv_row(&row, 4, line, sizeof(line)) == KG_OK);
    row.left_angle = INFINITY;
    CHECK(kg_session_csv_row(&row, 3, line, sizeof(line)) == KG_OK);
    CHECK_TEXT(line, "4294967295,4294967295,-2147483648,-2147483648,,-360.000,right,"
                     "-180.000,-180.000,1.000,1");
}

static void test_turkish_locale_writes_a_point(void)
{
    kg_session_row_t row = encoder_row();
    char line[KG_SESSION_CSV_ROW_MAX];

    if (setlocale(LC_NUMERIC, "tr-TR") == NULL && setlocale(LC_NUMERIC, "tr_TR.UTF-8") == NULL) {
        printf("  note: no Turkish locale here, the decimal point is not tested\n");
        return;
    }
    CHECK(kg_session_csv_row(&row, 4, line, sizeof(line)) == KG_OK);
    CHECK_TEXT(line, "1000,7,-12,34,12.5000,-0.0180,,,,,0");
    setlocale(LC_NUMERIC, "C");
}

int main(void)
{
    test_golden_session_csv();
    test_characters_a_file_name_cannot_have();
    test_small_buffers_are_refused();
    test_longest_row();
    test_turkish_locale_writes_a_point();
    return kg_test_result("session_csv");
}
